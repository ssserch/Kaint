# Copyright 2026 Kaint authors
# Distributed under the terms of the GNU General Public License v3

EAPI=8

inherit cmake xdg

DESCRIPTION="Image editor with layers, effects, GIF animation and 3D models, built with C++20 and Qt 6"
HOMEPAGE="https://github.com/ssserch/Kaint"

# libdatachannel (online collaboration) is not in ::gentoo: it is bundled, with its submodules, at
# the versions Kaint's CMakeLists.txt downloads elsewhere.
DC_PV=0.24.6
PLOG_COMMIT=94899e0b926ac1b0f4750bfbd495167b4a6ae9ef
USRSCTP_COMMIT=fec583d54493f879d2ae44a743423bf8a04371ab
JUICE_COMMIT=b89c792e3612faf2f12cf35bcc56857313a06be3
SRC_URI="collab? (
	https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v${DC_PV}.tar.gz -> libdatachannel-${DC_PV}.tar.gz
	https://github.com/SergiusTheBest/plog/archive/${PLOG_COMMIT}.tar.gz -> plog-${PLOG_COMMIT}.tar.gz
	https://github.com/paullouisageneau/usrsctp/archive/${USRSCTP_COMMIT}.tar.gz -> usrsctp-${USRSCTP_COMMIT}.tar.gz
	https://github.com/paullouisageneau/libjuice/archive/${JUICE_COMMIT}.tar.gz -> libjuice-${JUICE_COMMIT}.tar.gz
)"

if [[ ${PV} == 9999 ]]; then
	inherit git-r3
	EGIT_REPO_URI="https://github.com/ssserch/Kaint.git"
else
	SRC_URI+=" https://github.com/ssserch/Kaint/archive/refs/tags/v${PV}.tar.gz -> ${P}.tar.gz"
	S="${WORKDIR}/Kaint-${PV}"
	KEYWORDS="~amd64 ~arm64"
fi

LICENSE="GPL-3 MIT collab? ( MPL-2.0 BSD )"
SLOT="0"
IUSE="+codecs +collab kde mono +multimedia +pdf test"
RESTRICT="!test? ( test )"

# Gentoo builds without network access: OpenD2D (cargo) and the .NET plugin system (NuGet) are
# turned off, and libdatachannel comes from SRC_URI instead of being downloaded. PDFs are opened
# with Poppler: Qt PDF would need dev-qt/qtwebengine (Chromium) built from source.
DEPEND="
	dev-qt/qtbase:6[gui,network,widgets,dbus]
	dev-qt/qtsvg:6
	sys-libs/zlib
	codecs? (
		media-libs/libwebp:=
		media-libs/libavif:=
		media-libs/libjxl:=
		media-libs/libheif:=
	)
	collab? ( dev-libs/openssl:= )
	kde? ( kde-frameworks/kwindowsystem:6 )
	multimedia? ( dev-qt/qtmultimedia:6 )
	pdf? ( app-text/poppler:=[qt6] )
"
RDEPEND="${DEPEND}
	kde-frameworks/breeze-icons:6
	mono? (
		dev-lang/mono
		dev-dotnet/libgdiplus
	)
"
BDEPEND="
	dev-qt/qttools:6[linguist]
	virtual/pkgconfig
	mono? ( dev-lang/mono )
"

src_unpack() {
	if [[ ${PV} == 9999 ]]; then
		git-r3_src_unpack
	fi
	default
}

src_prepare() {
	if use collab; then
		# GitHub's archives come without submodules: each one goes in deps/.
		local dc="${WORKDIR}/libdatachannel-${DC_PV}" dep
		mkdir -p "${dc}/deps" || die
		for dep in plog:${PLOG_COMMIT} usrsctp:${USRSCTP_COMMIT} libjuice:${JUICE_COMMIT}; do
			rm -rf "${dc}/deps/${dep%%:*}" || die
			mv "${WORKDIR}/${dep%%:*}-${dep#*:}" "${dc}/deps/${dep%%:*}" || die
		done
	fi
	cmake_src_prepare
}

src_configure() {
	local mycmakeargs=(
		-DBUILD_TESTING=$(usex test)
		-DKAINT_UPDATE_CHECK=OFF
		-DKAINT_OPEND2D=OFF
		-DKAINT_PDN5_HOST=OFF
		-DKAINT_P2P=$(usex collab)
		-DKAINT_DATACHANNEL_SOURCE=$(usex collab "${WORKDIR}/libdatachannel-${DC_PV}" "")
		-DKAINT_MODERN_CODECS=$(usex codecs)
		-DKAINT_PDN_BRIDGE=$(usex mono)
		-DKAINT_PDF=$(usex pdf)
		-DKAINT_PDF_BACKEND=poppler
		$(cmake_use_find_package kde KF6WindowSystem)
		$(cmake_use_find_package multimedia Qt6Multimedia)
	)
	cmake_src_configure
}

src_test() {
	# ui_smoke drives the whole interface offscreen and depends on window sizes and timing: it is
	# run while developing Kaint, not here.
	local myctestargs=( -E ui_smoke )
	cmake_src_test
}

pkg_postinst() {
	xdg_pkg_postinst
	elog "Optional: media-video/ffmpeg for audio (MP3, OGG, FLAC...) and video export in the GIF editor,"
	elog "kde-frameworks/kimageformats:6 and dev-qt/qtimageformats:6 for more image formats."
}
