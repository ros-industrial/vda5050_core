find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
find_package(pybind11 REQUIRED)
find_package(pybind11_json REQUIRED)

pybind11_add_module(_core
  src/core.cpp
  src/types.cpp
  src/client.cpp
  src/master.cpp
  src/rmf_migration.cpp
  src/transport.cpp
)

target_link_libraries(_core
  PRIVATE
    vda5050_core::logger
    vda5050_core::client
    vda5050_core::master
    pybind11_json
)

target_include_directories(_core
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

if(SKBUILD)
  # Install for scikit-build-core
  install(TARGETS
    _core
    DESTINATION .
  )

  # Manual RPATH patching
  if(APPLE)
    set(origin_token "@loader_path")
  else()
    set(origin_token "$ORIGIN")
  endif()
  set_target_properties(_core
    PROPERTIES
      INSTALL_RPATH "${origin_token}/lib"
  )
  set_target_properties(
      vda5050_logger
      vda5050_validation
      vda5050_transport
      vda5050_execution
      vda5050_client
      vda5050_layout
      vda5050_master
    PROPERTIES
      INSTALL_RPATH "${origin_token}"
  )
else()
  set(PYTHON_INSTALL_DIR "lib/python${Python_VERSION_MAJOR}.${Python_VERSION_MINOR}/site-packages")

  # TODO(anyone): egg installation to make package detectable by pip
  install(
    DIRECTORY ${PROJECT_NAME}/
    DESTINATION ${PYTHON_INSTALL_DIR}/${PROJECT_NAME}
  )

  install(TARGETS
    _core
    DESTINATION ${PYTHON_INSTALL_DIR}/${PROJECT_NAME}
  )

  # export python path as hooks used by ament_cmake
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/share/${PROJECT_NAME}/hook/pythonpath.dsv "prepend-non-duplicate;PYTHONPATH;${PYTHON_INSTALL_DIR}")
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/share/${PROJECT_NAME}/hook/pythonpath.dsv DESTINATION share/${PROJECT_NAME}/hook)

  # Python tests are not registered in sanitizer builds.
  # TODO(anyone): run them in sanitizer builds by preloading the sanitizer runtime using LD_PRELOAD, e.g.
  # https://github.com/ros-industrial/rmf2_scheduler/blob/ed4d12533f9b284f5e103732ed638cc9d3f5a88e/rmf2_scheduler_py/test/unit/CMakeLists.txt#L11-L52
  if(BUILD_TESTING AND NOT (CMAKE_CXX_FLAGS MATCHES "-fsanitize="))
    find_package(ament_cmake_pytest QUIET)

    if(ament_cmake_pytest_FOUND)
      ament_add_pytest_test(test_py_types_json
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_types_json.py
        APPEND_ENV PYTHONPATH=${CMAKE_INSTALL_PREFIX}/${PYTHON_INSTALL_DIR}
        TIMEOUT 120
      )

      ament_add_pytest_test(test_py_client
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_client.py
        APPEND_ENV PYTHONPATH=${CMAKE_INSTALL_PREFIX}/${PYTHON_INSTALL_DIR}
        TIMEOUT 120
      )

      ament_add_pytest_test(test_py_master
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_master.py
        APPEND_ENV PYTHONPATH=${CMAKE_INSTALL_PREFIX}/${PYTHON_INSTALL_DIR}
        TIMEOUT 120
      )

      ament_add_pytest_test(test_py_rmf_migration
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rmf_migration.py
        APPEND_ENV PYTHONPATH=${CMAKE_INSTALL_PREFIX}/${PYTHON_INSTALL_DIR}
        TIMEOUT 120
      )
    endif()
  endif()
endif()
