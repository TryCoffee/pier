# KWin only loads an effect built for its exact version, so the package version names that KWin.
# It asks for "at least" that KWin, never "exactly": a KWin update must not be held back by it. Until
# the rebuilt package is installed KWin skips the effect and the dock's shelf is Frosted.
%global pier_version 0.1.0
%global kwin_version %(rpm -q --qf '%%{version}' kwin-devel 2>/dev/null | grep -E '^[0-9.]+$' || echo 0)

Name:           pier-dock-trueglass
Version:        %{pier_version}.kwin%{kwin_version}
Release:        1%{?dist}
Summary:        True Glass (liquid glass) shelf style for the Pier dock, a KWin effect
License:        GPL-3.0-or-later AND GPL-2.0-or-later
URL:            https://github.com/TryCoffee/pier
Source0:        %{url}/archive/refs/tags/v%{pier_version}.tar.gz#/pier-%{pier_version}.tar.gz
ExclusiveArch:  x86_64

BuildRequires:  cmake
BuildRequires:  gcc-c++
BuildRequires:  kwin-devel
BuildRequires:  ninja-build
# what KWin's CMake package asks for
BuildRequires:  extra-cmake-modules
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  pkgconfig(epoxy)
BuildRequires:  pkgconfig(libdrm)
BuildRequires:  pkgconfig(vulkan)
BuildRequires:  pkgconfig(wayland-server)
BuildRequires:  cmake(KF6Config)
BuildRequires:  cmake(KF6ItemModels)
BuildRequires:  cmake(KF6KIO)
BuildRequires:  cmake(KF6WindowSystem)
BuildRequires:  cmake(LayerShellQt)
BuildRequires:  cmake(LibTaskManager)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6Widgets)

Requires:       kwin >= %{kwin_version}
Requires:       pier-dock

%description
The KWin effect behind the Pier dock's True Glass style: the desktop bends at
the shelf's edges. It draws behind the dock only. Choose it in Dock Settings,
Shelf, Style. Built for KWin %{kwin_version}; after a KWin update the shelf is
Frosted until this package is updated too.

%prep
%autosetup -n pier-%{pier_version}

%build
%cmake -G Ninja
%cmake_build --target pier_trueglass

%install
DESTDIR=%{buildroot} cmake --install %{_vpath_builddir} --component trueglass

%files
%license LICENSE
%{_qt6_plugindir}/kwin/effects/plugins/pier_trueglass.so

%changelog
* Mon Dec 07 2026 TryCoffee <108859537+TryCoffee@users.noreply.github.com> - 0.1.0-1
- First package
