// EXT-01: the JavaScript host on its own (no project, no JUCE): what a program can do, what it cannot, and its limits.
#include "ScriptHost.h"

#include <cstdio>

using alien::script::HostLimits;
using alien::script::HostResult;
using alien::script::runJavaScript;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what.c_str()); ++failures; }
}
static const std::string project = R"({"tempo":120,"tracks":[{"name":"Bass","gain":0.5},{"name":"Lead","gain":1}]})";
static HostResult run(const std::string& program, const HostLimits& limits = {}) { return runJavaScript(program, project, limits); }
static void fails(const std::string& program, const std::string& part, int line = 0) {
    const auto r = run(program);
    check(!r.ok && r.commands.empty() && r.error.find(part) != std::string::npos && (line == 0 || r.line == line),
          "\"" + program + "\" fails with \"" + part + "\" (got \"" + r.error + "\" at line " + std::to_string(r.line) + ")");
}

static void commandTests() {
    auto r = run("for (let i = 0; i < 3; ++i) run('SetRackStep', { pattern: 0, channel: 1, step: i * 4, on: true });");
    check(r.ok && r.commands == "{\"version\":1,\"commands\":[{\"command\":\"SetRackStep\",\"args\":{\"pattern\":0,\"channel\":1,\"step\":0,\"on\":true}},\n"
                                "{\"command\":\"SetRackStep\",\"args\":{\"pattern\":0,\"channel\":1,\"step\":4,\"on\":true}},\n"
                                "{\"command\":\"SetRackStep\",\"args\":{\"pattern\":0,\"channel\":1,\"step\":8,\"on\":true}}]}", "a loop makes a batch in order");
    r = run("project.tracks.forEach((t, track) => { if (/bass/i.test(t.name)) run('SetTrackVolume', { track, gain: t.gain / 3 }); });");
    check(r.ok && r.commands.find("{\"track\":0,\"gain\":0.166666666667}") != std::string::npos, "a program reads the project, and numbers are kept to 12 digits");
    r = run("log('tempo', project.tempo, { a: [1] }); console.log('two');");
    check(r.ok && r.commands.empty() && r.log == "tempo 120 {\"a\":[1]}\ntwo", "log joins its parts (got \"" + r.log + "\")");
    r = run("run('CreateTrack');");
    check(r.ok && r.commands.find("\"args\":{}") != std::string::npos, "arguments can be left out");
    r = run("run('RenameTrack', { track: 0, name: 'Caf\xC3\xA9 \"1\"' });");
    check(r.ok && r.commands.find("Caf\xC3\xA9 \\\"1\\\"") != std::string::npos, "UTF-8 and quotes survive");
    r = run("log('before'); run('A'); throw new Error('stop');");
    check(!r.ok && r.log == "before" && r.commands.empty(), "a failed program keeps its log and gives no commands");
    HostLimits few;
    few.commands = 2;
    r = run("run('A'); run('B');", few);
    check(r.ok, "as many commands as allowed");
    r = run("run('A');\nrun('B');\nrun('C');", few);
    check(!r.ok && r.error.find("up to 2 commands") != std::string::npos && r.line == 3, "one command too many names its line (got " + std::to_string(r.line) + ")");
    r = run("for (let i = 0; i < 5000; ++i) log(i);");
    check(r.ok && r.log.size() < 2000 && r.log.find("left out") != std::string::npos, "a long log is cut short");
}

static void jsonTests() {
    // JSON.stringify is wrapped (see the prelude), and must still be the one programs know.
    const auto r = run("const o = { b: 1, a: [1, { b: 2, c: 3 }], n: null, u: undefined, d: new Date(0), s: new String('t'), f() {} };\n"
                       "log(JSON.stringify(o)); log(JSON.stringify(o, ['a', 'b'])); log(JSON.stringify(o, (k, v) => k === 'a' ? undefined : v));\n"
                       "log(JSON.stringify([1, { x: 2 }], null, 2)); log(JSON.stringify(undefined) === undefined, JSON.stringify('q'));");
    check(r.ok && r.log == "{\"b\":1,\"a\":[1,{\"b\":2,\"c\":3}],\"n\":null,\"d\":\"1970-01-01T00:00:00.000Z\",\"s\":\"t\"}\n"
                           "{\"a\":[1,{\"b\":2}],\"b\":1}\n{\"b\":1,\"n\":null,\"d\":\"1970-01-01T00:00:00.000Z\",\"s\":\"t\"}\n"
                           "[\n  1,\n  {\n    \"x\": 2\n  }\n]\ntrue \"q\"", "JSON.stringify works as usual (got \"" + r.log + "\" " + r.error + ")");
    fails("const a = {}; a.a = a; JSON.stringify(a);", "circular", 1);
    check(run("log((function (a, b) { return this.x + a + b; }).bind({ x: 1 }, 2).bind(null)(3));").log == "6", "so does bind");
}

static void errorTests() {
    fails("let a = 1;\nlet b = ;\n", "SyntaxError", 2);
    fails("let a = 1;\n\nmissing(a);", "missing", 3);
    fails("missing(a);", "missing", 1);
    fails("\n\nmissing(a);", "missing", 3);
    fails("const f = () => missing(a);\n\nf();", "missing", 3);   // a function on one line has no line of its own: the call's
    fails("typo = 3;", "typo");
    fails("throw 'plain text';", "plain text");
    fails("throw null;", "null");
    fails("run(5);", "command name", 1);
    fails("run('A', [1]);", "must be an object");
    fails("run('SetTempo', { bpm: 0 / 0 });", "bpm of SetTempo is not a number");
    fails("project.tempo = 5;", "read-only");
    fails("project.tracks[0].name = 'x';", "read-only");
    fails("project.tracks.push({});", "TypeError");
    fails("(async () => { run('A'); await 1; run('B'); })();", "not supported");
    fails("(async () => { throw new Error('lost'); })();", "not supported");
    fails("import('x');", "not supported");
}

static void sandboxTests() {
    for (const char* name : {"require", "process", "std", "os", "fetch", "XMLHttpRequest", "WebAssembly", "setTimeout", "load", "print", "Deno", "scriptArgs"})
        check(run(std::string("if (typeof ") + name + " !== 'undefined') throw new Error('here');").ok, std::string("a program has no ") + name);
    const auto globals = run("log(Object.keys(globalThis).sort().join());");
    check(globals.log == "console,log,project,run", "only these names are added (got \"" + globals.log + "\")");
    check(run("globalThis.kept = 1;").ok && run("if (typeof kept !== 'undefined') throw new Error('kept');").ok, "nothing is kept from one run to the next");
    // Breaking the built-ins only hurts the program that does it.
    const auto r = run("Array.prototype.join = () => '{\"version\":1,\"commands\":\"forged\"}'; JSON.stringify = null; run('A');");
    check(r.ok && r.commands.find("forged") != std::string::npos, "a program can only ever return text, which is checked afterwards");
    check(run("run('A');").commands.find("forged") == std::string::npos, "...and the next one starts clean");
}

static void limitTests() {
    HostLimits quick;
    quick.time = std::chrono::milliseconds(200);
    const auto begin = std::chrono::steady_clock::now();
    auto r = run("while (true) {}", quick);
    const auto took = std::chrono::steady_clock::now() - begin;
    check(!r.ok && !r.abandoned && r.error.find("longer than 200 ms") != std::string::npos && took < std::chrono::milliseconds(1200), "an endless loop is stopped (got \"" + r.error + "\")");
    r = run("try { while (true) {} } catch (e) {} run('A');", quick);
    check(!r.ok, "a program cannot catch the stop");
    r = run("const kept = []; while (true) kept.push('x'.repeat(100000) + kept.length);");
    check(!r.ok && !r.abandoned && r.error.find("too much memory") != std::string::npos, "a program that fills memory is stopped (got \"" + r.error + "\")");
    r = run("const f = n => f(n + 1) + 1; f(0);");
    check(!r.ok && r.error.find("stack overflow") != std::string::npos, "endless recursion is stopped (got \"" + r.error + "\")");
    // Each of these recurses somewhere else in the engine: calls, the parsers, regular expressions, JSON and built-ins.
    for (const char* program : {"class A { get x() { return this.x; } } new A().x;", "const p = '('.repeat(100000); (0, eval)(p);",
                                "JSON.parse('['.repeat(1000000));", "new RegExp('('.repeat(100000));", "/^(?:a|b)*c/.test('ab'.repeat(1000000)); throw new Error('ok');",
                                "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; JSON.stringify(a);",
                                "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; JSON.stringify(a, ['x']);",
                                "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; log(a);", "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; run('A', { a });",
                                "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; a.flat(Infinity);",
                                "let a = []; for (let i = 0; i < 100000; ++i) a = [a]; String(a);",
                                "let p = {}; for (let i = 0; i < 100000; ++i) p = new Proxy(p, {}); p.x;",
                                "let f = function () {}; for (let i = 0; i < 100000; ++i) { f = f.bind(); Object.defineProperty(f, 'name', { value: '' }); } Reflect.construct(Object, [], f);",
                                "const o = { toString() { return `${this}`; } }; `${o}`;", "[3, 1, 2].sort(function f() { return [2, 1].sort(f); });"}) {
        const auto deep = run(program);
        check(!deep.ok && !deep.abandoned && !deep.error.empty(), std::string("deep recursion is an error, not a crash: ") + program + " (got \"" + deep.error + "\")");
    }
    check(run("let a = []; for (let i = 0; i < 100000; ++i) a = [a]; run('A');").ok, "a deep value can be thrown away");
    check(run("run('A');").ok, "the next program runs");

    // Last, because it leaves a thread behind: one built-in operation that never looks at the clock.
    quick.grace = std::chrono::milliseconds(200);
    r = run("Array.prototype.indexOf.call({ length: 2 ** 53 - 1 }, 1);", quick);
    check(!r.ok && r.abandoned && r.error.find("restart") != std::string::npos, "a program that cannot be stopped is left behind (got \"" + r.error + "\")");
    r = run("run('A');");
    check(!r.ok && !r.abandoned && r.error.find("still running") != std::string::npos, "...and no other starts beside it");
}

int main() {
    commandTests();
    jsonTests();
    errorTests();
    sandboxTests();
    limitTests();
    if (failures) { std::fprintf(stderr, "%d check(s) failed\n", failures); return 1; }
    std::puts("PASS: JavaScript host (commands, errors, sandbox, limits)");
    return 0;
}
