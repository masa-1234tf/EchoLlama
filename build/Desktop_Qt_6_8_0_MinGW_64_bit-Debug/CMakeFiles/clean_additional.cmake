# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "Debug")
  file(REMOVE_RECURSE
  "CMakeFiles\\EchoLlama_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\EchoLlama_autogen.dir\\ParseCache.txt"
  "EchoLlama_autogen"
  )
endif()
