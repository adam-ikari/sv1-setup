# SPDX-License-Identifier: MIT
#
# Built inside the target image so that the Qt/KF6 ABI always matches.

Name:           sv1-touchpad
Version:        1.0.0
Release:        10%{?dist}
Summary:        Circular touchpad scrolling for the Panasonic Let's Note SV1
License:        MIT
URL:            https://github.com/example/sv1-setup
Source0:        %{name}-%{version}.tar.gz
Source1:        sv1-power-stage.tar.gz

# Fedora 43 does not define these macros; define them explicitly.
%global sv1_userunitdir %{_prefix}/lib/systemd/user
%global sv1_udevrulesdir %{_prefix}/lib/udev/rules.d
%global sv1_unitdir %{_prefix}/lib/systemd/system

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  cmake
BuildRequires:  extra-cmake-modules
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtdeclarative-devel
BuildRequires:  kf6-kcoreaddons-devel
BuildRequires:  kf6-kconfig-devel
BuildRequires:  kf6-kcmutils-devel
BuildRequires:  kf6-ki18n-devel

Requires:       systemd
Requires:       kf6-kcmutils
Requires:       kf6-kirigami
Requires:       kf6-kconfig
Requires:       python3-jeepney

%description
Circular ("ring") scrolling for the round touchpad of the Panasonic Let's
Note CF-SV1, with a KDE System Settings module for its sensitivity.

The wheelpad-go daemon (MIT, patched for two finger window dragging) is
included: normal pointer events, tap-to-click, two finger right click and
ring scrolling all work; two finger scrolling is replaced by dragging the
window under the pointer.

%prep
%setup -q

%build
make -C daemon clean
make -C daemon CFLAGS="%{optflags} -std=gnu11"
cmake -S kcm -B kcm-build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DKDE_INSTALL_LIBDIR=%{_lib}
cmake --build kcm-build -j%{_smp_build_ncpus}

%install
make -C daemon install DESTDIR=%{buildroot}
DESTDIR=%{buildroot} cmake --install kcm-build

# CPU/fan power management (acpi_call + panafanpwr), staged by power/build-power.sh
tar -C %{buildroot} -xzf %{SOURCE1}

install -D -p -m0644 systemd/sv1-touchpad.service %{buildroot}%{sv1_userunitdir}/sv1-touchpad.service
install -D -p -m0644 udev/70-sv1-touchpad.rules %{buildroot}%{sv1_udevrulesdir}/70-sv1-touchpad.rules

# wheelpad-go and the KDE settings bridge
install -D -p -m0755 wheelpad/bin/wheelpad-go %{buildroot}%{_libexecdir}/sv1-wheelpad-go
install -D -p -m0755 wheelpad/sv1-wheelpad %{buildroot}%{_bindir}/sv1-wheelpad
install -D -p -m0755 wheelpad/sv1-sync-config.sh %{buildroot}%{_bindir}/sv1-sync-config
install -D -p -m0644 wheelpad/config.toml %{buildroot}%{_sysconfdir}/wheelpad/config.toml

for u in wheelpad.service sv1-config-sync.service sv1-config-sync.path; do
    install -D -p -m0644 wheelpad/$u %{buildroot}%{sv1_userunitdir}/$u
done
install -d %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants
ln -s ../wheelpad.service %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants/wheelpad.service
install -d %{buildroot}%{sv1_userunitdir}/default.target.wants
ln -s ../sv1-config-sync.path %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-config-sync.path

%files
%license LICENSE
%doc README.md
%{_bindir}/sv1-touchpad
%{_bindir}/sv1-wheelpad
%{_bindir}/sv1-sync-config
%{_libexecdir}/sv1-wheelpad-go
%config(noreplace) %{_sysconfdir}/wheelpad/config.toml
%{sv1_userunitdir}/sv1-touchpad.service
%{sv1_userunitdir}/wheelpad.service
%{sv1_userunitdir}/sv1-config-sync.service
%{sv1_userunitdir}/sv1-config-sync.path
%{sv1_userunitdir}/graphical-session.target.wants/wheelpad.service
%{sv1_userunitdir}/default.target.wants/sv1-config-sync.path
%{sv1_udevrulesdir}/70-sv1-touchpad.rules
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1touchpad.so
%{_datadir}/applications/kcm_sv1touchpad.desktop
%{_bindir}/panafanpwr
%{_bindir}/panafanpwrd
%{_libexecdir}/sv1-power/panafanpwr.py
%{_libexecdir}/sv1-power/panafanpwrd.py
%{_bindir}/sv1-acpi-call
%{_datadir}/sv1-acpi-call/src/
%{_datadir}/sv1-acpi-call/prebuilt/*/acpi_call.ko
%{sv1_unitdir}/sv1-acpi-call.service
%{sv1_unitdir}/multi-user.target.wants/sv1-acpi-call.service
%{sv1_unitdir}/panafanpwrd-ppd.service.d/override.conf
%config(noreplace) %{_sysconfdir}/panafanpwrd.conf
%{sv1_unitdir}/panafanpwrd.socket
%{sv1_unitdir}/panafanpwrd-ppd.service
%{sv1_unitdir}/panafanpwrd-resume.service
%{sv1_unitdir}/multi-user.target.wants/panafanpwrd-ppd.service
%{sv1_unitdir}/sockets.target.wants/panafanpwrd.socket
%{sv1_unitdir}/sleep.target.wants/panafanpwrd-resume.service

%post
depmod -a >/dev/null 2>&1 || true

%changelog
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-10
- Make acpi_call loading resilient across kernel upgrades
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-9
- Vendor panafanpwr source; auto-build/load acpi_call per kernel at boot
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-8
- Add panafanpwr + acpi_call for SV1 CPU power mode and fan control
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-7
- Match KDE native settings style: slider plus spin box for each value
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-6
- Use coarser 5-unit slider steps in the KDE-native slider style
* Fri Nov 27 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-5
- Use coarser 5-unit steps for the KCM sliders
* Fri Nov 27 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-4
- Add two finger drag enable switch and adjustable drag speed to the KCM
* Fri Nov 27 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-3
- Integrate wheelpad-go (with two finger window dragging), user services and
  KDE settings bridge into the system layer
* Thu Nov 26 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-2
- Simplified KCM UI, fixed ring gesture triggering
* Thu Nov 26 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-1
- Initial package: ring scrolling daemon, KCM, user service and udev rule
