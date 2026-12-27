# Translations: one Qt Linguist file per language
# (translations/freesbee-terminal_<lang>.ts), compiled to .qm files that
# freesbee-terminal loads at startup. Needs Qt LinguistTools (qt6-tools on
# FreeBSD); without it, the app builds in English only.
#
# To refresh strings after editing sources:
#   cmake --build build --target terminal_update_translations

find_package(Qt6 6.7 QUIET COMPONENTS LinguistTools)
if(NOT Qt6LinguistTools_FOUND)
    message(STATUS "freesbee-terminal: Qt LinguistTools (6.7+) NOT found, building without translations")
    return()
endif()

set(terminal_ts_files
    ${CMAKE_CURRENT_SOURCE_DIR}/freesbee-terminal_pt_BR.ts
)

qt_add_lupdate(
    SOURCE_TARGETS terminal_engine freesbee-terminal
    TS_FILES ${terminal_ts_files}
    NO_GLOBAL_TARGET
    LUPDATE_TARGET terminal_update_translations
    OPTIONS -no-obsolete -locations relative
)

qt_add_lrelease(
    TS_FILES ${terminal_ts_files}
    QM_FILES_OUTPUT_VARIABLE terminal_qm_files
    OPTIONS -silent
)

set_source_files_properties(${terminal_qm_files} PROPERTIES GENERATED TRUE)
add_custom_target(terminal_translations ALL DEPENDS ${terminal_qm_files})
foreach(qm IN LISTS terminal_qm_files)
    get_filename_component(name ${qm} NAME)
    add_custom_command(TARGET terminal_translations POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${qm} ${CMAKE_BINARY_DIR}/translations/${name})
endforeach()

install(FILES ${terminal_qm_files}
    DESTINATION ${CMAKE_INSTALL_DATADIR}/freesbee-terminal/translations)
