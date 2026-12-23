add_library(rm-discovery STATIC DiscoveredInstances.cpp DiscoveredInstances.h DnsMessage.cpp DnsMessage.h
    InstanceBrowser.cpp InstanceBrowser.h)
add_library(rm::discovery ALIAS rm-discovery)
target_include_directories(rm-discovery PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-discovery PUBLIC Qt6::Core Qt6::Network)
