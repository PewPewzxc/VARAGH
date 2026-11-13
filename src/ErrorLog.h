#pragma once

// /.crosspoint/error.log: every LOG_ERR line, with the date and free memory, so
// a problem on a real reader can be traced afterwards. Nothing is written while
// nothing fails. Past 16 KB the file becomes error.log.old (one kept).
namespace ErrorLog {

// The first line of this session in the log ("v=... reset=..."); written only
// once something is logged.
void setSession(const char* note);

// True when lines are waiting. flush() appends them; call it from the main
// loop with no render running, and before sleep.
bool pending();
void flush();

}  // namespace ErrorLog
