if(NOT DEFINED MAM)
  message(FATAL_ERROR "MAM is required")
endif()

execute_process(COMMAND "${MAM}" live --help
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
if(NOT result STREQUAL "0" OR NOT output MATCHES "produces audio" OR
   NOT output MATCHES "--output-device-id" OR NOT output MATCHES "--cutoff-cc" OR
   NOT output MATCHES "--resonance-cc" OR NOT output MATCHES "--env-mod-cc" OR
   NOT error STREQUAL "" OR output MATCHES "starting up")
  message(FATAL_ERROR "Live MIDI help must bypass engine startup: ${result}\n${output}\n${error}")
endif()

function(expect_invalid expected)
  execute_process(COMMAND "${MAM}" live midi ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10)
  if(NOT result STREQUAL "2" OR NOT output STREQUAL "" OR NOT error MATCHES "${expected}" OR error MATCHES "starting up")
    message(FATAL_ERROR "Invalid live selection must fail before device activation: ${result}\n${output}\n${error}")
  endif()
endfunction()

expect_invalid("nonzero signed 32-bit" --source-id 0 --output-device-id 1 --seconds 1)
expect_invalid("nonzero unsigned 32-bit" --source-id -42 --output-device-id 0 --seconds 1)
expect_invalid("finite number" --source-id -42 --output-device-id 1 --seconds nan)
expect_invalid("requires --source-id" --source-id -42 --seconds 1)
expect_invalid("integer between 1 and 16" --source-id -42 --output-device-id 1 --seconds 1 --channel 17)
expect_invalid("finite number between -60 and -6" --source-id -42 --output-device-id 1 --seconds 1 --gain-db 0)
expect_invalid("excluding sustain CC64" --source-id -42 --output-device-id 1 --seconds 1 --cutoff-cc 64)
expect_invalid("integer between 0 and 119" --source-id -42 --output-device-id 1 --seconds 1 --resonance-cc 120)
expect_invalid("integer between 0 and 119" --source-id -42 --output-device-id 1 --seconds 1 --env-mod-cc 1.5)
expect_invalid("must be distinct" --source-id -42 --output-device-id 1 --seconds 1 --cutoff-cc 71)
expect_invalid("Duplicate --cutoff-cc" --source-id -42 --output-device-id 1 --seconds 1 --cutoff-cc 70 --cutoff-cc 21)
expect_invalid("Missing value for --env-mod-cc" --source-id -42 --output-device-id 1 --seconds 1 --env-mod-cc)
