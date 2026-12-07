# FunBox emulator: make a build copy of an effect's main source file.
#   cmake -DIN=<effect.cpp> -DOUT=<copy.cpp> -P rewrite_main.cmake
#
# Two changes, on the same lines (so compiler messages keep the line numbers of
# the original file, see the #line directive):
#   int main(void)     ->  int fb_effect_main()
#   first while(1) / while(true) / for(;;) after main  ->  while(fb_main_loop_tick())
# The original file in software/ does not change.

if(NOT DEFINED IN OR NOT DEFINED OUT)
    message(FATAL_ERROR "rewrite_main.cmake: set IN and OUT")
endif()

file(READ "${IN}" content)

# 1. main() -> fb_effect_main()
string(REGEX MATCH "int[ \t\r\n]+main[ \t]*\\([ \t]*(void)?[ \t]*\\)" main_sig "${content}")
if(main_sig STREQUAL "")
    message(FATAL_ERROR "rewrite_main.cmake: no 'int main(void)' in ${IN}")
endif()
string(FIND "${content}" "${main_sig}" main_pos)
string(LENGTH "${main_sig}" main_len)
string(SUBSTRING "${content}" 0 ${main_pos} head)
math(EXPR tail_pos "${main_pos} + ${main_len}")
string(SUBSTRING "${content}" ${tail_pos} -1 tail)

# 2. The first endless loop after main() -> while(fb_main_loop_tick())
string(REGEX MATCH "while[ \t]*\\([ \t]*(1|true)[ \t]*\\)|for[ \t]*\\([ \t]*;[ \t]*;[ \t]*\\)" loop "${tail}")
if(loop STREQUAL "")
    message(WARNING "rewrite_main.cmake: no while(1) loop in main() of ${IN}; "
                    "the emulator cannot stop this effect cleanly")
else()
    string(FIND "${tail}" "${loop}" loop_pos)
    string(LENGTH "${loop}" loop_len)
    string(SUBSTRING "${tail}" 0 ${loop_pos} before)
    math(EXPR after_pos "${loop_pos} + ${loop_len}")
    string(SUBSTRING "${tail}" ${after_pos} -1 after)
    set(tail "${before}while(fb_main_loop_tick())${after}")
endif()

set(result "#line 1 \"${IN}\"\n${head}int fb_effect_main()${tail}")

# Write only when the result changed, so an unchanged effect is not rebuilt
if(EXISTS "${OUT}")
    file(READ "${OUT}" old)
    if(old STREQUAL result)
        return()
    endif()
endif()
file(WRITE "${OUT}" "${result}")
