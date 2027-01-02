# SPLIT-01: split the three largest source files

- status: CommandEngine.cpp split ready for merge (pull request 1316); the other two files not started
- branch: claude/split-01-command-engine
- updated: 2027-01-02
- files: src/CommandEngine.cpp done; src/MainComponent.h and src/ToneEngine.cpp later, one pull request each
- plan: docs/LARGE_FILE_SPLIT_PLAN.md
- waiting on: MainComponent.h waits for pull request 1311 (and audit fix 3 if it changes the file); ToneEngine.cpp waits for audit fixes 1, 2, 3, 8 and pull request 1314
- format-bump: none
