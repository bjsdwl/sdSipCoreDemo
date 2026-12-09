add_executable(sipCoreSample sipCoreSample.c)
set_target_properties(sipCoreSample PROPERTIES OUTPUT_NAME sdSipCoreDemo)
target_include_directories(sipCoreSample PRIVATE
  "${CMAKE_SOURCE_DIR}/../sdSecureGateway/commlibs/include/os")
if(WIN32)
  target_include_directories(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/../sdSecureGateway/.externals/install/ext_pthread/Debug-x64/include")
endif()
target_link_libraries(sipCoreSample PRIVATE sdsipcore)
if(WIN32)
  target_compile_definitions(sipCoreSample PRIVATE _SD_WINDOWS_)
  target_link_libraries(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/../sdSecureGateway/build-clangd/lib/sd_os.lib")
elseif(CMAKE_CROSSCOMPILING AND sdTargetName STREQUAL "hi3511c")
  target_compile_definitions(sipCoreSample PRIVATE _SD_LINUX_ _SD_MUSL_ _SD_ARM_ _SD_ARM_32_)
  target_link_libraries(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/hi3511c/lib/libsd_os.so")
else()
  target_link_libraries(sipCoreSample PRIVATE
    "${CMAKE_SOURCE_DIR}/linux/lib/libsd_os.so")
endif()

if(WIN32)
  set_target_properties(sipCoreSample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}/windows/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_SOURCE_DIR}/windows/bin"
  )
elseif(CMAKE_CROSSCOMPILING AND sdTargetName STREQUAL "hi3511c")
  set_target_properties(sipCoreSample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/hi3511c/bin"
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "\$ORIGIN/../lib"
  )
  target_link_options(sipCoreSample PRIVATE "LINKER:-rpath-link,${SDSIPCORE_RUNTIME_DIR}")
else()
  set_target_properties(sipCoreSample PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/linux/bin"
    BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "\$ORIGIN/../lib"
  )
  target_link_options(sipCoreSample PRIVATE "LINKER:-rpath-link,${SDSIPCORE_RUNTIME_DIR}")
endif()
