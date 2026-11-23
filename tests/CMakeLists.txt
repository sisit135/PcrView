find_package(Qt6 6.6 REQUIRED COMPONENTS Test Widgets Quick)
find_package(KF6Config 6.0 REQUIRED)
find_package(PlasmaQuick 6.0 REQUIRED)

add_executable(tst_pcrview tst_pcrview.cpp)
target_link_libraries(tst_pcrview PRIVATE
    Qt6::Test Qt6::Widgets Qt6::Quick
    Plasma::Plasma Plasma::PlasmaQuick KF6::ConfigQml
)
add_dependencies(tst_pcrview org.kde.pcrview)

# Exercise the actual package and compiled applet without installing into /usr.
file(COPY "${PROJECT_SOURCE_DIR}/package/"
     DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/data/plasma/plasmoids/org.kde.pcrview")

add_test(NAME pcrview-integration COMMAND tst_pcrview)
set_tests_properties(pcrview-integration PROPERTIES
    TIMEOUT 30
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_PLUGIN_PATH=${CMAKE_BINARY_DIR}/bin;XDG_DATA_DIRS=${CMAKE_CURRENT_BINARY_DIR}/data:/usr/share"
)
