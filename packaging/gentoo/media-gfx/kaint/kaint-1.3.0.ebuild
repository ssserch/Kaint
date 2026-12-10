# Copyright 2026 Kaint authors
# Distributed under the terms of the GNU General Public License v3

EAPI=8

inherit cmake xdg

DESCRIPTION="Image editor with layers, effects, GIF animation and 3D models, built with C++20 and Qt 6"
HOMEPAGE="https://github.com/ssserch/Kaint"

if [[ ${PV} == 9999 ]]; then
	inherit git-r3
	EGIT_REPO_URI="https://github.com/ssserch/Kaint.git"
else
	SRC_URI="https://github.com/ssserch/Kaint/archive/refs/tags/v${PV}.tar.gz -> ${P}.tar.gz"
	S="${WORKDIR}/Kaint-${PV}"
	KEYWORDS="~amd64 ~arm64"
fi

LICENSE="GPL-3 MIT"
SLOT="0"
IUSE="+codecs +collab kde mono +multimedia pdf test"
RESTRICT="!test? ( test )"

# Gentoo builds without network access: OpenD2D (cargo) and the .NET plugin system (NuGet) are
# turned off, and libdatachannel comes from the system instead of being downloaded.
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
	collab? ( net-libs/libdatachannel:= )
	kde? ( kde-frameworks/kwindowsystem:6 )
	multimedia? ( dev-qt/qtmultimedia:6 )
	pdf? ( dev-qt/qtwebengine:6[pdfium] )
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

src_configure() {
	local mycmakeargs=(
		-DBUILD_TESTING=$(usex test)
		-DKAINT_UPDATE_CHECK=OFF
		-DKAINT_OPEND2D=OFF
		-DKAINT_PDN5_HOST=OFF
		-DKAINT_P2P=$(usex collab)
		-DKAINT_MODERN_CODECS=$(usex codecs)
		-DKAINT_PDN_BRIDGE=$(usex mono)
		-DKAINT_PDF=$(usex pdf)
		$(cmake_use_find_package kde KF6WindowSystem)
		$(cmake_use_find_package multimedia Qt6Multimedia)
	)
	cmake_src_configure
}

pkg_postinst() {
	xdg_pkg_postinst
	elog "Optional: media-video/ffmpeg for audio (MP3, OGG, FLAC...) and video export in the GIF editor,"
	elog "kde-frameworks/kimageformats:6 and dev-qt/qtimageformats:6 for more image formats."
}
