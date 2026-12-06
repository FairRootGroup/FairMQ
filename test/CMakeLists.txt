################################################################################
# Copyright (C) 2014-2023 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH  #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

include(GTestHelper)

#############################
# FairMQ Testsuites/helpers #
#############################

if(FairLogger_VERSION VERSION_LESS 1.9.0 AND FairLogger_VERSION VERSION_GREATER_EQUAL 1.7.0)
  LIST(APPEND definitions FAIR_MIN_SEVERITY=trace)
endif()

if(definitions)
  set(definitions DEFINITIONS ${definitions})
endif()

set(test_environment)
if(ENABLE_SANITIZER_LEAK)
  get_filename_component(lsan_supps "${CMAKE_CURRENT_SOURCE_DIR}/leak_sanitizer_suppressions.txt" ABSOLUTE)
  list(APPEND test_environment "LSAN_OPTIONS=set:suppressions=${lsan_supps}")
endif()
# Run the tests against an alternative runtime library directory, e.g. a
# tsan-instrumented libstdc++. Set per test (not at the job level), because
# such a library must only be loaded into instrumented executables.
if(FAIRMQ_TEST_LD_LIBRARY_PATH)
  list(APPEND test_environment "LD_LIBRARY_PATH=path_list_prepend:${FAIRMQ_TEST_LD_LIBRARY_PATH}")
endif()
if(test_environment)
  set(environment ENVIRONMENT ${test_environment})
endif()

add_testhelper(runTestDevice
    SOURCES
    helper/runTestDevice.cxx
    helper/LocaleWarmup.h
    helper/devices/TestPairLeft.h
    helper/devices/TestPairRight.h
    helper/devices/TestPollIn.h
    helper/devices/TestPollOut.h
    helper/devices/TestPub.h
    helper/devices/TestPull.h
    helper/devices/TestPush.h
    helper/devices/TestRep.h
    helper/devices/TestReq.h
    helper/devices/TestSub.h
    helper/devices/TestDevice.h
    helper/devices/TestStateAction.h
    helper/devices/TestTransferTimeout.h

    LINKS FairMQ
    ${definitions}
)

set(RUN_TEST_DEVICE "${PROJECT_BINARY_DIR}/test/testhelper_runTestDevice")
set(FAIRMQ_BIN_DIR ${PROJECT_BINARY_DIR}/fairmq)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/runner.cxx.in ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/TestEnvironment.h.in ${CMAKE_CURRENT_BINARY_DIR}/TestEnvironment.h)

add_testsuite(Protocols
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    protocols/_pair.cxx
    protocols/_pub_sub.cxx
    protocols/_push_pull.cxx
    protocols/_req_rep.cxx
    protocols/_push_pull_multipart.cxx

    LINKS FairMQ
    DEPENDS testhelper_runTestDevice
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_SOURCE_DIR}/protocols
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

add_testsuite(Parts
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    parts/_access.cxx
    parts/_add_part.cxx
    parts/_iterator_interface.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_SOURCE_DIR}/parts
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(Message
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    message/_message.cxx

    LINKS FairMQ PicoSHA2
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_SOURCE_DIR}/message
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

add_testsuite(Region
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    region/_creation.cxx
    region/_region.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_SOURCE_DIR}/region
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

add_testsuite(Device
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    device/TestSender.h
    device/TestReceiver.h
    device/_multiple_devices.cxx
    device/_version.cxx
    device/_config.cxx
    device/_data_callbacks.cxx
    device/_runner.cxx
    device/_waitfor.cxx
    device/_exceptions.cxx
    device/_error_state.cxx
    device/_signals.cxx
    device/_transitions.cxx

    LINKS FairMQ
    DEPENDS testhelper_runTestDevice
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_SOURCE_DIR}/device
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

set(VERSION_MAJOR 1)
set(VERSION_MINOR 1)
set(VERSION_PATCH 0)
set(VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH})
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/helper/plugins/dummy.h.in ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins/dummy.h)
add_testlib(FairMQPlugin_test_dummy
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins/dummy.h
    helper/plugins/dummy.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins
    HIDDEN
    VERSION ${VERSION}
)

set(VERSION_MAJOR 2)
set(VERSION_MINOR 2)
set(VERSION_PATCH 0)
set(VERSION ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH})
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/helper/plugins/dummy2.h.in ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins/dummy2.h)
add_testlib(fairmq-plugin-test_dummy2
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins/dummy2.h
    helper/plugins/dummy2.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR}/helper/plugins
    HIDDEN
    VERSION ${VERSION}
)

add_testsuite(Plugins
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    plugins/_plugin.cxx
    plugins/_plugin_manager.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS FairMQPlugin_test_dummy fairmq-plugin-test_dummy2
    TIMEOUT 20
    ${environment}
)

add_testsuite(PluginsPrelinked
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    plugins/_plugin_manager_prelink.cxx

    LINKS FairMQ FairMQPlugin_test_dummy fairmq-plugin-test_dummy2
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(PluginServices
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    plugin_services/_config.cxx
    plugin_services/_control.cxx
    plugin_services/Fixture.h

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(StateMachine
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    state_machine/_state_machine.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(EventManager
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    event_manager/_event_manager.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(Properties
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    properties/_jsonparser.cxx
    properties/_properties.cxx
    properties/_suboptparser.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(Tools
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    tools/_network.cxx
    tools/_spawn.cxx
    tools/_tools.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 5
    ${environment}
)

add_testsuite(Channel
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    channel/_channel.cxx
    channel/_tcp.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${environment}
)

add_testsuite(Transport
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    transport/_factory.cxx
    transport/_transfer_timeout.cxx
    transport/_options.cxx
    transport/_shmem.cxx
    transport/_shm_allocation.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

add_testsuite(Poller
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    poller/_poller.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

add_testsuite(MemoryResources
    SOURCES
    ${CMAKE_CURRENT_BINARY_DIR}/runner.cxx
    memory_resources/_memory_resources.cxx

    LINKS FairMQ
    INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}
             ${CMAKE_CURRENT_BINARY_DIR}
    TIMEOUT 20
    ${definitions}
    ${environment}
)

if(BUILD_TIDY_TOOL)
  add_subdirectory(tidy)
endif()
