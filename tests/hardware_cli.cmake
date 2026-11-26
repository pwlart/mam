if(NOT DEFINED MAM)
  message(FATAL_ERROR "MAM is required")
endif()
execute_process(COMMAND "${MAM}" hardware --help
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result STREQUAL "0" OR NOT output MATCHES "midi-monitor" OR NOT error STREQUAL "")
  message(FATAL_ERROR "Hardware help must bypass engine startup: ${result}\n${output}\n${error}")
endif()
execute_process(COMMAND "${MAM}" hardware midi-monitor --source-id 0 --seconds 1
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result STREQUAL "2" OR NOT output STREQUAL "" OR NOT error MATCHES "nonzero signed 32-bit" OR error MATCHES "starting up")
  message(FATAL_ERROR "Invalid hardware selection must fail before engine/backend startup: ${result}\n${output}\n${error}")
endif()
execute_process(COMMAND "${MAM}" hardware midi-monitor --source-id -42 --seconds nan
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result STREQUAL "2" OR NOT output STREQUAL "" OR NOT error MATCHES "finite number" OR error MATCHES "starting up")
  message(FATAL_ERROR "Invalid duration must fail without opening MIDI: ${result}\n${output}\n${error}")
endif()
