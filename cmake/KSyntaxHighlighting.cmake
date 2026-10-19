# KSyntaxHighlighting (KDE Frameworks 6.24, MIT; third_party/KSyntaxHighlighting), which colours code in
# Changes and the built-in editor. Built here without KDE's extra-cmake-modules: a static library, its
# ECM-generated headers written by hand in gitease/, and the language definitions indexed and packed
# into the library as a Qt resource at build time, as upstream does with QRC_SYNTAX.

set(ksh_root "${CMAKE_SOURCE_DIR}/third_party/KSyntaxHighlighting")

# Language files left out of the program by name (e.g. "go.xml"), should a licence ever require it.
set(GITEASE_SYNTAX_LEFT_OUT "" CACHE STRING "Syntax definition files not packed into GitEase")

# ---- the indexer: a build-time tool that checks every definition, shrinks it and writes the index ----
add_executable(katehighlightingindexer
    "${ksh_root}/src/indexer/katehighlightingindexer.cpp"
    "${ksh_root}/src/lib/worddelimiters.cpp")
target_include_directories(katehighlightingindexer PRIVATE "${ksh_root}/gitease" "${ksh_root}/src/lib")
target_link_libraries(katehighlightingindexer PRIVATE Qt6::Core)
set_target_properties(katehighlightingindexer PROPERTIES
    AUTOMOC OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools")

# ---- the definitions ----
file(GLOB ksh_definitions CONFIGURE_DEPENDS
    "${ksh_root}/data/syntax/*.xml" "${ksh_root}/data/generated/*.xml")
foreach(left_out IN LISTS GITEASE_SYNTAX_LEFT_OUT)
    list(FILTER ksh_definitions EXCLUDE REGEX "/${left_out}$")
endforeach()

set(ksh_out "${CMAKE_BINARY_DIR}/ksyntaxhighlighting")
set(ksh_compressed "${ksh_out}/compressed")
file(MAKE_DIRECTORY "${ksh_compressed}")
set(ksh_listing_body "")
set(ksh_qrc_body "")
set(ksh_compressed_files "")
foreach(definition IN LISTS ksh_definitions)
    get_filename_component(definition_name "${definition}" NAME)
    string(APPEND ksh_listing_body "<file>${definition}</file>\n")
    string(APPEND ksh_qrc_body "<file alias=\"${definition_name}\">${ksh_compressed}/${definition_name}</file>\n")
    list(APPEND ksh_compressed_files "${ksh_compressed}/${definition_name}")
endforeach()
file(WRITE "${ksh_out}/syntax-listing.qrc" "<!DOCTYPE RCC>\n<RCC>${ksh_listing_body}</RCC>\n")
file(WRITE "${ksh_out}/syntax-data.qrc"
    "<!DOCTYPE RCC>\n<RCC version=\"1.0\">\n<qresource prefix=\"/org.kde.syntax-highlighting/syntax\">\n"
    "<file alias=\"index.katesyntax\">${ksh_out}/index.katesyntax</file>\n${ksh_qrc_body}</qresource>\n</RCC>\n")

# The indexer needs Qt's libraries at build time; on Windows they are not beside it yet.
add_custom_command(
    OUTPUT "${ksh_out}/index.katesyntax" ${ksh_compressed_files}
    COMMAND "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            "$<TARGET_FILE:katehighlightingindexer>"
            "${ksh_out}/index.katesyntax"
            "${ksh_root}/data/schema/language.xsd"
            "${ksh_out}/syntax-listing.qrc"
            "${ksh_compressed}"
    DEPENDS katehighlightingindexer ${ksh_definitions} "${ksh_root}/data/schema/language.xsd"
    COMMENT "Indexing the syntax definitions"
    VERBATIM)
add_custom_command(
    OUTPUT "${ksh_out}/qrc_syntax-data.cpp"
    COMMAND Qt6::rcc --name syntax_data -o "${ksh_out}/qrc_syntax-data.cpp" "${ksh_out}/syntax-data.qrc"
    DEPENDS "${ksh_out}/index.katesyntax" ${ksh_compressed_files} "${ksh_out}/syntax-data.qrc"
    VERBATIM)
set_source_files_properties("${ksh_out}/qrc_syntax-data.cpp" PROPERTIES SKIP_AUTOMOC ON SKIP_AUTOUIC ON)

# ---- the library ----
add_library(gitease_ksyntaxhighlighting STATIC
    "${ksh_root}/gitease/ksyntaxhighlighting_logging.cpp"
    "${ksh_root}/src/lib/abstracthighlighter.cpp"
    "${ksh_root}/src/lib/context.cpp"
    "${ksh_root}/src/lib/contextswitch.cpp"
    "${ksh_root}/src/lib/definition.cpp"
    "${ksh_root}/src/lib/foldingregion.cpp"
    "${ksh_root}/src/lib/format.cpp"
    "${ksh_root}/src/lib/highlightingdata.cpp"
    "${ksh_root}/src/lib/keywordlist.cpp"
    "${ksh_root}/src/lib/repository.cpp"
    "${ksh_root}/src/lib/rule.cpp"
    "${ksh_root}/src/lib/state.cpp"
    "${ksh_root}/src/lib/syntaxhighlighter.cpp"
    "${ksh_root}/src/lib/theme.cpp"
    "${ksh_root}/src/lib/themedata.cpp"
    "${ksh_root}/src/lib/wildcardmatcher.cpp"
    "${ksh_root}/src/lib/worddelimiters.cpp"
    "${ksh_out}/qrc_syntax-data.cpp")
# Upstream's colour themes come along because Repository asks for them; GitEase colours from its own.
qt_add_resources(gitease_ksyntaxhighlighting_themes "${ksh_root}/data/themes/theme-data.qrc" OPTIONS --name theme_data)
target_sources(gitease_ksyntaxhighlighting PRIVATE ${gitease_ksyntaxhighlighting_themes})
target_compile_definitions(gitease_ksyntaxhighlighting PRIVATE HAS_SYNTAX_RESOURCE)
target_include_directories(gitease_ksyntaxhighlighting SYSTEM PUBLIC "${ksh_root}/include" "${ksh_root}/gitease")
target_include_directories(gitease_ksyntaxhighlighting PRIVATE "${ksh_root}/src/lib")
target_link_libraries(gitease_ksyntaxhighlighting PUBLIC Qt6::Gui)
set_target_properties(gitease_ksyntaxhighlighting PROPERTIES POSITION_INDEPENDENT_CODE ON)
