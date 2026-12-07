# Plasma's task library keeps its interface within a series (6.8.x). No upper limit: the dock itself
# says when it is too old for a newer Plasma, and must never hold back a system upgrade.
%global plasma_series %(rpm -q --qf '%%{version}' plasma-workspace-devel 2>/dev/null | grep -oE '^[0-9]+\.[0-9]+' || echo 6.8)

Name:           pier-dock
Version:        0.1.0
Release:        1%{?dist}
Summary:        macOS-style dock for KDE Plasma 6 on Wayland
License:        GPL-3.0-or-later
URL:            https://github.com/TryCoffee/pier
Source0:        %{url}/archive/refs/tags/v%{version}.tar.gz#/pier-%{version}.tar.gz
ExclusiveArch:  x86_64

BuildRequires:  cmake
BuildRequires:  desktop-file-utils
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  systemd-rpm-macros
BuildRequires:  cmake(KF6Config)
BuildRequires:  cmake(KF6ItemModels)
BuildRequires:  cmake(KF6KIO)
BuildRequires:  cmake(KF6WindowSystem)
BuildRequires:  cmake(LayerShellQt)
BuildRequires:  cmake(LibTaskManager)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6Widgets)

# loaded while running (QML modules, the desktop itself, ktrash6), so the automatic requirements miss them
Requires:       kf6-kio-core
Requires:       kf6-kirigami
Requires:       kf6-qqc2-desktop-style
Requires:       plasma-workspace >= %{plasma_series}
Recommends:     pier-dock-trueglass

%description
A dock for KDE Plasma 6 on Wayland with smooth magnification, KDE's own task
model, window dodging and a settings window that applies changes live.

Start it with your session: systemctl --user enable --now pier

%prep
%autosetup -n pier-%{version}

%build
%cmake -G Ninja -DPIER_SYSTEMD_USER_DIR=lib/systemd/user -DPIER_PORTABLE_QML=ON -DPIER_TRUEGLASS=OFF
%cmake_build

%install
%cmake_install

%check
%ctest
desktop-file-validate %{buildroot}%{_datadir}/applications/pier.desktop
desktop-file-validate %{buildroot}%{_datadir}/applications/pier-settings.desktop

%post
%systemd_user_post pier.service

%preun
%systemd_user_preun pier.service

%postun
%systemd_user_postun_with_restart pier.service

%files
%license LICENSE
%{_bindir}/pier
%{_datadir}/applications/pier.desktop
%{_datadir}/applications/pier-settings.desktop
%{_userunitdir}/pier.service

%changelog
* Mon Dec 07 2026 TryCoffee <108859537+TryCoffee@users.noreply.github.com> - 0.1.0-1
- First package
