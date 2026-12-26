# SPDX-License-Identifier: MIT

# The web interface. Also used by its tests.
set(web_dir ${CMAKE_CURRENT_LIST_DIR})
target_sources(app PRIVATE ${web_dir}/logstore.cpp ${web_dir}/preferencestore.cpp ${web_dir}/webserver.cpp ${web_dir}/webtask.cpp
	${web_dir}/network.cpp ${web_dir}/upgrade.cpp)
zephyr_linker_sources(SECTIONS ${web_dir}/sections.ld)
zephyr_linker_section(NAME http_resource_desc_panel_service KVMA RAM_REGION GROUP RODATA_REGION)

# The page, as one file.
set(page_dir ${web_dir}/../../web)
set(page_script ${web_dir}/../../scripts/buildpage.py)
set(page ${CMAKE_CURRENT_BINARY_DIR}/page.html)
add_custom_command(OUTPUT ${page} COMMAND ${PYTHON_EXECUTABLE} ${page_script} ${page}
	DEPENDS ${page_script} ${page_dir}/index.html ${page_dir}/style.css ${page_dir}/parameters.json ${page_dir}/panel.js ${page_dir}/page.js)
generate_inc_file_for_target(app ${page} ${ZEPHYR_BINARY_DIR}/include/generated/index.html.gz.inc --gzip)

# The page's login keys must be random. Zephyr takes its test generator without an error if
# the board's own one is off, which would make them predictable. native_sim has no other.
if(CONFIG_TEST_CSPRNG_GENERATOR AND NOT CONFIG_ARCH_POSIX)
  message(FATAL_ERROR "This board has no random number generator switched on. On an ESP32, enable trng0 in its devicetree.")
endif()
