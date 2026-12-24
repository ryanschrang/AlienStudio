// QuickJS is one very large header, which JUCE carries (juce_javascript, not linked here: its wrapper has no memory limit).
// It is compiled in this file only.
#if defined(_MSC_VER) && ! defined(__clang__)
 // It leaves its stack check out for this compiler, and endless recursion would then end the whole app. These two names are
 // all the check needs. ScriptHostTests has programs that recurse in each way it guards.
 #include <intrin.h>
 #define CONFIG_STACK_CHECK
 #define __builtin_frame_address(level) _AddressOfReturnAddress()
#endif
#include <juce_javascript/choc/javascript/choc_javascript_QuickJS.h>
#if defined(_MSC_VER) && ! defined(__clang__)
 #undef __builtin_frame_address
#endif

#include "ScriptHost.h"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace alien::script {
namespace {

namespace qjs = choc::javascript::quickjs;
using namespace choc::javascript::quickjs;   // the JS_ macros name its types
using Clock = std::chrono::steady_clock;

// Everything the program can reach is made here, in JavaScript. It returns the function that hands over the results, which
// the program never sees. Numbers keep 12 digits, which the JSON script format can always hold.
constexpr char prelude[] = R"js((function (projectText, maxCommands, maxLines) {
  'use strict';
  const { parse } = JSON, native = JSON.stringify, { isArray } = Array, { create } = Object;
  // The engine does not watch its stack while it writes nested values, only when it calls a function. So there is always a
  // function to call for each value, and a value nested too deep is an error like any other endless recursion.
  const stringify = (value, replacer, space) => {
    if (typeof replacer === 'function') return native(value, replacer, space);
    if (!isArray(replacer)) return native(value, (key, item) => item, space);
    const keys = replacer.filter(key => typeof key === 'string' || typeof key === 'number' || key instanceof String || key instanceof Number).map(String);
    return native(value, (key, item) => {
      if (item === null || typeof item !== 'object' || isArray(item) || item instanceof String || item instanceof Number || item instanceof Boolean) return item;
      const kept = create(null);
      for (const name of keys) kept[name] = item[name];
      return kept;
    }, space);
  };
  Object.defineProperty(JSON, 'stringify', { value: stringify, configurable: true, writable: true });
  // Nor does it when it looks through a chain of bound functions.
  const { apply } = Reflect, bindNative = Function.prototype.bind, bound = new WeakMap(), { get, set } = WeakMap.prototype;
  Object.defineProperty(Function.prototype, 'bind', { configurable: true, writable: true, value: { bind(...args) {
    const made = apply(bindNative, this, args), depth = (apply(get, bound, [this]) ?? 0) + 1;
    if (depth > 100) throw new RangeError('A function was bound too many times.');
    apply(set, bound, [made, depth]);
    return made;
  } }.bind });
  const commands = [], lines = [];
  const freeze = value => {
    for (const child of Object.values(value)) if (child && typeof child === 'object') freeze(child);
    return Object.freeze(value);
  };
  const give = (name, value) => Object.defineProperty(globalThis, name, { value, configurable: true, enumerable: true });
  give('project', freeze(parse(projectText)));
  give('run', (command, args = {}) => {
    if (typeof command !== 'string') throw new TypeError('run() needs a command name, such as run("SetTempo", { bpm: 120 }).');
    if (args === null || typeof args !== 'object' || Array.isArray(args)) throw new TypeError('The arguments of ' + command + ' must be an object.');
    if (commands.length >= maxCommands) throw new RangeError('A script can run up to ' + maxCommands + ' commands.');
    commands.push('{"command":' + stringify(command) + ',"args":' + stringify(args, (key, value) => {
      if (typeof value !== 'number') return value;
      if (!Number.isFinite(value)) throw new RangeError((key || 'A value') + ' of ' + command + ' is not a number.');
      return Number(value.toPrecision(12));
    }) + '}');
  });
  const log = (...parts) => {
    if (lines.length > maxLines) return;
    lines.push(lines.length === maxLines ? '(more lines were left out)'
      : parts.map(part => typeof part === 'string' ? part : (stringify(part) ?? String(part))).join(' ').slice(0, 500));
  };
  give('log', log);
  give('console', Object.freeze({ log }));
  return what => what === 'log' ? lines.join('\n')
    : commands.length ? '{"version":1,"commands":[' + commands.join(',\n') + ']}' : '';
}))js";

struct Job {
    std::string program, project;
    HostLimits limits;
    Clock::time_point deadline;
    std::mutex mutex;
    std::condition_variable changed;
    bool done{}, abandoned{};
    HostResult result;
};

std::atomic<int> leftBehind{0};   // programs that are still running after they were given up on

class Engine {
public:
    explicit Engine(Job& j) : job(j), runtime(JS_NewRuntime()) {
        if (runtime == nullptr) return;
        JS_SetMemoryLimit(runtime, job.limits.memoryBytes);
        JS_SetMaxStackSize(runtime, job.limits.stackBytes);
        JS_SetInterruptHandler(runtime, [](JSRuntime*, void* self) -> int { return static_cast<Engine*>(self)->late() ? 1 : 0; }, this);
        JS_SetHostPromiseRejectionTracker(runtime, [](JSContext*, JSValueConst, JSValueConst, JS_BOOL, void* self) {
            static_cast<Engine*>(self)->rejected = true;
        }, this);
        context = JS_NewContext(runtime);
    }
    ~Engine() {
        if (context != nullptr) { JS_FreeValue(context, finish); JS_FreeContext(context); }
        if (runtime != nullptr) JS_FreeRuntime(runtime);
    }
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    HostResult run() {
        if (context == nullptr) return failed("The script engine could not start.");
        const JSValue make = JS_Eval(context, prelude, sizeof(prelude) - 1, "console", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(make)) return failure();
        JSValue args[]{JS_NewStringLen(context, job.project.data(), job.project.size()),
                       JS_NewInt32(context, job.limits.commands), JS_NewInt32(context, job.limits.logLines)};
        finish = JS_Call(context, make, JS_UNDEFINED, 3, args);
        for (auto& value : args) JS_FreeValue(context, value);
        JS_FreeValue(context, make);
        if (JS_IsException(finish)) return failure();

        const JSValue value = JS_Eval(context, job.program.c_str(), job.program.size(), "script", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_STRICT);
        const bool threw = JS_IsException(value) != 0;
        JS_FreeValue(context, value);
        if (threw) { auto result = failure(); result.log = collect("log"); return result; }
        if (rejected || JS_IsJobPending(runtime)) {
            auto result = failed("Scripts run straight through. Promises and async functions are not supported.");
            result.log = collect("log");
            return result;
        }
        HostResult result;
        result.commands = collect("commands");
        result.log = collect("log");
        if (!broken.empty()) return failed(broken);
        result.ok = true;
        return result;
    }

private:
    bool late() const { return Clock::now() >= job.deadline; }
    static HostResult failed(std::string why) { HostResult r; r.error = std::move(why); return r; }

    std::string text(JSValueConst value) {
        std::size_t length = 0;
        const char* chars = JS_ToCStringLen2(context, &length, value, 0);
        if (chars == nullptr) { JS_FreeValue(context, JS_GetException(context)); return {}; }
        std::string copy(chars, length);
        JS_FreeCString(context, chars);
        return copy;
    }
    std::string property(JSValueConst object, const char* name) {
        const JSValue value = JS_GetPropertyStr(context, object, name);
        if (JS_IsException(value)) { JS_FreeValue(context, JS_GetException(context)); return {}; }
        auto result = JS_IsUndefined(value) ? std::string{} : text(value);
        JS_FreeValue(context, value);
        return result;
    }
    std::string collect(const char* what) {
        JSValue name = JS_NewString(context, what);
        const JSValue value = JS_Call(context, finish, JS_UNDEFINED, 1, &name);
        JS_FreeValue(context, name);
        if (JS_IsException(value)) { broken = failure().error; return {}; }
        auto result = text(value);
        JS_FreeValue(context, value);
        return result;
    }
    HostResult failure() {
        const JSValue thrown = JS_GetException(context);
        HostResult r;
        if (late()) r.error = "The script took longer than " + std::to_string(job.limits.time.count()) + " ms and was stopped.";
        else {
            const bool object = JS_IsObject(thrown) != 0;
            const auto name = object ? property(thrown, "name") : std::string{}, message = object ? property(thrown, "message") : std::string{};
            r.error = !message.empty() ? (name.empty() ? message : name + ": " + message) : text(thrown);
            if (message == "out of memory") r.error = "The script used too much memory and was stopped.";
            if (r.error.empty()) r.error = "The script failed.";
            if (object) {
                const auto stack = property(thrown, "stack");
                if (const auto at = stack.find("script:"); at != std::string::npos) r.line = std::atoi(stack.c_str() + at + 7);
                else if (stack.find("<eval> (script)") != std::string::npos) r.line = 1;   // no line table: all of it is on line 1
            }
        }
        JS_FreeValue(context, thrown);
        return r;
    }

    Job& job;
    JSRuntime* runtime{};
    JSContext* context{};
    JSValue finish = JS_UNDEFINED;
    bool rejected{};
    std::string broken;
};

} // namespace

HostResult runJavaScript(const std::string& program, const std::string& project, const HostLimits& limits) {
    HostResult refused;
    if (leftBehind.load() > 0) {
        refused.error = "An earlier script is still running and cannot be stopped. Save your project and restart Alien Studio to run scripts again.";
        return refused;
    }
    auto job = std::make_shared<Job>();
    job->program = program;
    job->project = project;
    job->limits = limits;
    job->deadline = Clock::now() + limits.time;
    // A thread of its own: the engine looks at the clock in loops and calls, but not inside one long built-in operation
    // (a slow regular expression, a search through a huge array). Such a program is left behind and the app carries on.
    std::thread worker([job] {
        HostResult result;
        try { result = Engine(*job).run(); }
        catch (const std::exception&) { result = {}; result.error = "The script used too much memory and was stopped."; }
        const std::lock_guard lock(job->mutex);
        job->result = std::move(result);
        job->done = true;
        if (job->abandoned) --leftBehind;
        job->changed.notify_all();
    });
    std::unique_lock lock(job->mutex);
    if (job->changed.wait_for(lock, limits.time + limits.grace, [&] { return job->done; })) {
        lock.unlock();
        worker.join();
        return std::move(job->result);
    }
    job->abandoned = true;
    ++leftBehind;
    lock.unlock();
    worker.detach();
    refused.abandoned = true;
    refused.error = "The script did not stop when its time was up. Your project was not changed. Save it and restart Alien Studio to run scripts again.";
    return refused;
}

} // namespace alien::script
