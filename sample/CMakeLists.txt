add_executable(sipCoreSample sipCoreSample.c)
set_target_properties(sipCoreSample PROPERTIES OUTPUT_NAME sdSipCoreDemo)
target_include_directories(sipCoreSample PRIVATE
  "${CMAKE_SOURCE_DIR}/../sdSecureGateway/commlibs/include/os"
  "${CMAKE_SOURCE_DIR}/../sdSecureGateway/.externals/install/ext_pthread/Debug-x64/include")
target_link_libraries(sipCoreSample PRIVATE sdsipcore)
if(WIN32)
  target_compile_definitions(sipCoreSample PRIVATE _SD_WINDOWS_)
  target_link_libraries(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/../sdSecureGateway/build-clangd/lib/sd_os.lib")
else()
  target_link_libraries(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/../sdSecureGateway/build-clangd/lib/libsd_os.so")
endif()

if(WIN32)
  set_target_properties(sipCoreSample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_SOURCE_DIR}/windows/bin"
  )
else()
  set_target_properties(sipCoreSample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/linux/bin"
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "\$ORIGIN/../lib"
  )
  target_link_options(sipCoreSample PRIVATE "LINKER:-rpath-link,${SDSIPCORE_RUNTIME_DIR}")
endif()
