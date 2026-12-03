find_package(Qt6 REQUIRED COMPONENTS Test)

function(hello_add_test name)
  qt_add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE hello_lib Qt6::Test)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

hello_add_test(JsonStoreTest)
hello_add_test(SettingsTest)
hello_add_test(LauncherModelTest)
