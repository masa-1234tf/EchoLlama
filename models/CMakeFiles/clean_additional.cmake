# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "Debug")
  file(REMOVE_RECURSE
  "CMakeFiles\\EchoLlama_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\EchoLlama_autogen.dir\\ParseCache.txt"
  "EchoLlama_autogen"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml-base_autogen.dir\\AutogenUsed.txt"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml-base_autogen.dir\\ParseCache.txt"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml-cpu_autogen.dir\\AutogenUsed.txt"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml-cpu_autogen.dir\\ParseCache.txt"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml_autogen.dir\\AutogenUsed.txt"
  "third_party\\whisper.cpp\\ggml\\src\\CMakeFiles\\ggml_autogen.dir\\ParseCache.txt"
  "third_party\\whisper.cpp\\ggml\\src\\ggml-base_autogen"
  "third_party\\whisper.cpp\\ggml\\src\\ggml-cpu_autogen"
  "third_party\\whisper.cpp\\ggml\\src\\ggml_autogen"
  "third_party\\whisper.cpp\\src\\CMakeFiles\\parakeet_autogen.dir\\AutogenUsed.txt"
  "third_party\\whisper.cpp\\src\\CMakeFiles\\parakeet_autogen.dir\\ParseCache.txt"
  "third_party\\whisper.cpp\\src\\CMakeFiles\\whisper_autogen.dir\\AutogenUsed.txt"
  "third_party\\whisper.cpp\\src\\CMakeFiles\\whisper_autogen.dir\\ParseCache.txt"
  "third_party\\whisper.cpp\\src\\parakeet_autogen"
  "third_party\\whisper.cpp\\src\\whisper_autogen"
  )
endif()
