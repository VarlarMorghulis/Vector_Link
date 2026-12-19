# Windows permits renaming a mapped executable even when it cannot be replaced.
if(EXISTS "${target}")
    get_filename_component(dir "${target}" DIRECTORY)
    get_filename_component(name "${target}" NAME)
    string(RANDOM LENGTH 12 suffix)
    set(previous "${dir}/CMakeFiles/${name}.running-${suffix}")
    file(MAKE_DIRECTORY "${dir}/CMakeFiles")
    file(RENAME "${target}" "${previous}")
    # Only mapped images survive removal. Retry those on the next link.
    file(GLOB old_images "${dir}/CMakeFiles/${name}.running-*")
    file(REMOVE ${old_images})
endif()
