# SPDX-License-Identifier: GPL-3.0-or-later
# Fetches Play! at a pinned commit with the submodules the core needs, then patches it.
# The mark names the patch too, so a changed patch is applied to an older tree as well.
file(MD5 ${PATCH} patch_id)
if(EXISTS ${DIR}/.zen1-ready-${COMMIT}-${patch_id})
    return()
endif()
find_package(Git REQUIRED)
function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE r)
    if(NOT r EQUAL 0)
        message(FATAL_ERROR "failed: ${ARGN}")
    endif()
endfunction()
if(NOT EXISTS ${DIR}/.git)
    run(${GIT_EXECUTABLE} clone --filter=blob:none https://github.com/jpd002/Play-.git ${DIR})
endif()
run(${GIT_EXECUTABLE} -C ${DIR} checkout -q -f ${COMMIT})
run(${GIT_EXECUTABLE} -C ${DIR} submodule update --init --recursive --depth 1
    deps/Framework deps/CodeGen deps/Nuanceur deps/libchdr deps/Dependencies)
run(${GIT_EXECUTABLE} -C ${DIR} submodule foreach --quiet --recursive "git checkout -q -f")
run(${GIT_EXECUTABLE} -C ${DIR} apply ${PATCH})
file(TOUCH ${DIR}/.zen1-ready-${COMMIT}-${patch_id})
