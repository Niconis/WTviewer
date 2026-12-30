file(SHA256 "${ARCHIVE}" digest)
get_filename_component(filename "${ARCHIVE}" NAME)
file(WRITE "${ARCHIVE}.sha256" "${digest}  ${filename}\n")
