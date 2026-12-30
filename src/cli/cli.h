#pragma once

// true if the arguments ask for the command line instead of the window
bool wantsCli(int argc, char** argv);

// parses argv and runs one command without a display, returns the exit code
int runCli(int argc, char** argv);
