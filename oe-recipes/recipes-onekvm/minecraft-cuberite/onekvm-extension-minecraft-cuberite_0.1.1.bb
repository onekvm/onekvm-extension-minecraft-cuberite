SUMMARY = "OneKVM Minecraft Cuberite server extension"
HOMEPAGE = "https://github.com/onekvm/onekvm-extension-minecraft-cuberite"
LICENSE = "GPL-3.0-only & Apache-2.0"
ONEKVM_CUBERITE_SOURCE ?= "${UNPACKDIR}/cuberite"
LIC_FILES_CHKSUM = "\
    file://LICENSE;md5=1ebbd3e34237af26da5dc08a4e440464 \
    file://${ONEKVM_CUBERITE_SOURCE}/LICENSE;md5=293baa23420e0385ff345343170fddeb \
"
PR = "r3"

ONEKVM_COMPONENT_GIT_URI ??= "git://github.com/onekvm/onekvm-extension-minecraft-cuberite.git;protocol=https;branch=main"
ONEKVM_COMPONENT_SRCREV ??= ""
ONEKVM_CUBERITE_URI = "gitsm://github.com/cuberite/cuberite.git;protocol=https;branch=master;name=cuberite;destsuffix=cuberite"
ONEKVM_CUBERITE_PATCH = "file://0001-Confirm-world-saves-at-shutdown.patch;patchdir=${ONEKVM_CUBERITE_SOURCE}"
SRC_URI = "\
    ${ONEKVM_COMPONENT_GIT_URI};name=extension;destsuffix=extension \
    ${ONEKVM_CUBERITE_URI} \
    ${ONEKVM_CUBERITE_PATCH} \
"
SRCREV_extension = "${ONEKVM_COMPONENT_SRCREV}"
SRCREV_cuberite = "7fd3fa5c9345a3f1b949c0988c4849db00a68486"
SRCREV_FORMAT = "extension_cuberite"
S = "${UNPACKDIR}/extension"

inherit cmake pkgconfig onekvm-extension

# The debug worktree supplies the extension only. Fetch pinned Cuberite too.
SRCTREECOVEREDTASKS = ""
python () {
    if d.getVar("EXTERNALSRC"):
        d.setVar("SRC_URI", "${ONEKVM_CUBERITE_URI} ${ONEKVM_CUBERITE_PATCH}")
}

DEPENDS += "json-c"
# Cuberite is a sibling source tree rather than ${S}; extend OE's standard
# debug path remapping so its binary and split debug symbols stay reproducible.
CFLAGS:append = " -ffile-prefix-map=${UNPACKDIR}=${TARGET_DBGSRC_DIR}"
CXXFLAGS:append = " -ffile-prefix-map=${UNPACKDIR}=${TARGET_DBGSRC_DIR}"

# Cuberite's unity generator writes absolute #include paths into generated
# translation units copied to the optional source package.  Runtime and debug
# binaries are remapped above; only those generated source files are exempt.
INSANE_SKIP:${PN}-src += "buildpaths"

ONEKVM_EXTENSION_ID = "minecraft-cuberite"
ONEKVM_EXTENSION_API_VERSION = "2"
ONEKVM_EXTENSION_MANIFEST_TEMPLATE = "${S}/manifest.json.in"

EXTRA_OECMAKE += " \
    -DCMAKE_INSTALL_PREFIX=${ONEKVM_EXTENSION_ROOT} \
    -DONEKVM_EXTENSION_VERSION=${PV} \
    -DONEKVM_EXTENSION_ARCH=${TARGET_ARCH} \
    -DONEKVM_CUBERITE_SOURCE=${ONEKVM_CUBERITE_SOURCE} \
    -DBUILD_TESTING=OFF \
"

# Cuberite BindingsProcessor.lua needs a host Lua 5.1 named `lua`.
onekvm_cuberite_host_lua () {
    mkdir -p ${B}/host-tools
    if [ ! -x ${B}/host-tools/lua ]; then
        lua_src=
        for src in ${ONEKVM_CUBERITE_SOURCE}/lib/lua/src/*.c; do
            case "$src" in
                */luac.c) continue ;;
            esac
            lua_src="$lua_src $src"
        done
        ${BUILD_CC} ${BUILD_CFLAGS} -O2 \
            -o ${B}/host-tools/lua $lua_src -lm
    fi
    export PATH="${B}/host-tools:${PATH}"
}

do_configure[prefuncs] += "onekvm_cuberite_host_lua"
do_compile[prefuncs] += "onekvm_cuberite_host_lua"
