# Vendored source builds; no network or host package manager required.
add_library(tinyxml2 STATIC tinyxml2/tinyxml2.cpp)
target_include_directories(tinyxml2 PUBLIC tinyxml2)
add_library(miniz STATIC miniz/miniz.c miniz/miniz_tdef.c miniz/miniz_tinfl.c miniz/miniz_zip.c)
target_compile_definitions(miniz PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
target_include_directories(miniz PUBLIC miniz)
add_library(cjson STATIC cjson/cJSON.c)
target_include_directories(cjson PUBLIC cjson)
target_compile_definitions(cjson PUBLIC CJSON_HIDE_SYMBOLS)
add_library(lua55 STATIC
    lua/lapi.c lua/lauxlib.c lua/lbaselib.c lua/lcode.c lua/lcorolib.c lua/lctype.c
    lua/ldblib.c lua/ldebug.c lua/ldo.c lua/ldump.c lua/lfunc.c lua/lgc.c lua/linit.c
    lua/liolib.c lua/llex.c lua/lmathlib.c lua/lmem.c lua/loadlib.c lua/lobject.c
    lua/lopcodes.c lua/loslib.c lua/lparser.c lua/lstate.c lua/lstring.c lua/lstrlib.c
    lua/ltable.c lua/ltablib.c lua/ltm.c lua/lundump.c lua/lutf8lib.c lua/lvm.c lua/lzio.c)
target_include_directories(lua55 PUBLIC lua)
add_library(ege_media STATIC codecs.c)
target_include_directories(ege_media PUBLIC miniaudio stb)
target_compile_definitions(ege_media PUBLIC MA_NO_ENCODING MA_NO_MP3 MA_NO_RESOURCE_MANAGER MA_NO_NODE_GRAPH MA_NO_ENGINE MA_NO_GENERATION)
if(MSVC)
  foreach(t IN ITEMS tinyxml2 miniz cjson lua55 ege_media)
    target_compile_definitions(${t} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${t} PRIVATE /W0)
  endforeach()
endif()
add_library(sevenzip STATIC
    lzma/7zBuf.c lzma/7zDec.c lzma/7zArcIn.c lzma/7zStream.c lzma/7zCrc.c lzma/7zCrcOpt.c
    lzma/Bcj2.c lzma/Bra.c lzma/Bra86.c lzma/BraIA64.c lzma/CpuArch.c lzma/Delta.c
    lzma/Lzma2Dec.c lzma/LzmaDec.c lzma/Ppmd7.c lzma/Ppmd7Dec.c)
target_include_directories(sevenzip PUBLIC lzma)
target_compile_definitions(sevenzip PRIVATE Z7_PPMD_SUPPORT Z7_EXTRACT_ONLY)

# Decoder-only libwebp: the APK's .png suffix is not a reliable codec ID.
file(GLOB webp_decoder CONFIGURE_DEPENDS webp/src/dec/*.c webp/src/utils/*.c webp/src/dsp/*.c)
add_library(ege_webp STATIC ${webp_decoder})
target_include_directories(ege_webp PUBLIC webp)
if(MSVC)
    target_compile_options(ege_webp PRIVATE /W0)
    set_source_files_properties(webp/src/dsp/lossless_avx2.c PROPERTIES COMPILE_OPTIONS /arch:AVX2)
endif()
