# SPDX-License-Identifier: GPL-3.0-or-later
# Merges the System 256 glue with the Play! libraries it uses into one
# relocatable object and makes every symbol local except zen1::sys256::*.
file(GLOB_RECURSE libs ${BIN}/*.a)
list(REMOVE_ITEM libs ${BIN}/libzen1_sys256_core.a)
set(merged ${OUT}.merged.o)
execute_process(COMMAND ${LD} -r -o ${merged}
    --whole-archive ${BIN}/libzen1_sys256_core.a --no-whole-archive
    --start-group ${libs} --end-group RESULT_VARIABLE r)
if(NOT r EQUAL 0)
    message(FATAL_ERROR "ld -r failed")
endif()
execute_process(COMMAND ${OBJCOPY} --wildcard --keep-global-symbol=_ZN4zen16sys256* -R .group ${merged} ${OUT}
    RESULT_VARIABLE r)
if(NOT r EQUAL 0)
    message(FATAL_ERROR "objcopy failed")
endif()
