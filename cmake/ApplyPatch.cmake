# Applies PATCH to the git checkout in the current directory, from a clean
# state, so that configuring twice applies it once.
execute_process(COMMAND ${GIT} checkout -q -- . COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND ${GIT} apply --whitespace=nowarn ${PATCH} COMMAND_ERROR_IS_FATAL ANY)
