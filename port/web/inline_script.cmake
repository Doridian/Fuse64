# The page (emcc --shell-file): port/web/shell.html with the compiled
# shell.ts (JS) put in where it says @FUSE64_SHELL_JS@ (port/CMakeLists.txt).
#   cmake -DHTML=shell.html -DJS=shell.js -DOUT=page.html -P inline_script.cmake
file(READ "${HTML}" html)
file(READ "${JS}" js)
string(FIND "${html}" "@FUSE64_SHELL_JS@" at)
if(at EQUAL -1)
    message(FATAL_ERROR "${HTML}: no @FUSE64_SHELL_JS@ for the script")
endif()
string(FIND "${js}" "</script" end)
if(NOT end EQUAL -1)
    message(FATAL_ERROR "${JS}: has </script in it, which would end the page's <script>")
endif()
string(REPLACE "@FUSE64_SHELL_JS@\n" "${js}" html "${html}")
file(WRITE "${OUT}" "${html}")
