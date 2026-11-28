# SPDX-License-Identifier: MIT
#
# Built inside the target image so that the Qt/KF6 ABI always matches.

Name:           sv1-touchpad
Version:        1.0.0
Release:        20%{?dist}
Summary:        Circular touchpad scrolling for the Panasonic Let's Note SV1
License:        MIT GPL-3.0-or-later
URL:            https://github.com/adam-ikari/sv1-setup
Source0:        %{name}-%{version}.tar.gz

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

The wheelpad-go daemon (MIT, patched for two finger window dragging) handles
normal pointer events, tap-to-click, two finger right click and ring
scrolling; two finger scrolling is replaced by dragging the window under the
pointer. panafanpwr (GPL-3.0-or-later) controls EC power modes and fan curves.

%prep
%setup -q

%build
cmake -S kcm -B kcm-build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DKDE_INSTALL_LIBDIR=%{_lib}
cmake --build kcm-build -j%{_smp_build_ncpus}

%install
DESTDIR=%{buildroot} cmake --install kcm-build

install -D -m0644 LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.sv1-setup
install -m0644 wheelpad/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.wheelpad-go
install -m0644 power/panafanpwr/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.panafanpwr
install -m0644 power/acpi_call-src/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.acpi-call

install -D -p -m0644 systemd/sv1-touchpad.service %{buildroot}%{sv1_userunitdir}/sv1-touchpad.service
install -D -p -m0644 udev/70-sv1-touchpad.rules %{buildroot}%{sv1_udevrulesdir}/70-sv1-touchpad.rules

# wheelpad-go and the KDE settings bridge
install -D -p -m0755 wheelpad/bin/wheelpad-go %{buildroot}%{_libexecdir}/sv1-wheelpad-go
install -D -p -m0755 wheelpad/sv1-wheelpad %{buildroot}%{_bindir}/sv1-wheelpad
install -D -p -m0755 keyboard/sv1-keyboard-layout %{buildroot}%{_bindir}/sv1-keyboard-layout
install -D -p -m0644 keyboard/sv1-keyboard-apply.service %{buildroot}%{sv1_unitdir}/sv1-keyboard-apply.service
install -D -p -m0644 keyboard/sv1-keyboard-apply.path %{buildroot}%{sv1_unitdir}/sv1-keyboard-apply.path
install -d %{buildroot}%{sv1_unitdir}/paths.target.wants
ln -s ../sv1-keyboard-apply.path %{buildroot}%{sv1_unitdir}/paths.target.wants/sv1-keyboard-apply.path
install -D -p -m0755 wheelpad/sv1-sync-config.sh %{buildroot}%{_bindir}/sv1-sync-config
install -D -p -m0755 fan/noise-calibrate.sh %{buildroot}%{_bindir}/sv1-fan-calibrate
install -D -p -m0755 fan/sv1-fan-curve %{buildroot}%{_bindir}/sv1-fan-curve
install -D -p -m0644 fan/sv1-fan-curve.conf %{buildroot}%{_sysconfdir}/sv1-fan-curve.conf
install -D -p -m0644 fan/sv1-fan-curve.service %{buildroot}%{sv1_unitdir}/sv1-fan-curve.service
install -D -p -m0644 wheelpad/config.toml %{buildroot}%{_sysconfdir}/wheelpad/config.toml

for u in wheelpad.service sv1-config-sync.service sv1-config-sync.path; do
    install -D -p -m0644 wheelpad/$u %{buildroot}%{sv1_userunitdir}/$u
done
install -d %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants
ln -s ../wheelpad.service %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants/wheelpad.service
install -d %{buildroot}%{sv1_userunitdir}/default.target.wants
ln -s ../sv1-config-sync.path %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-config-sync.path

# CPU/fan power management: always rebuild the module at boot from vendored
# source, so no kernel-specific binary artifact is needed at build time.
install -D -p -m0755 power/sv1-acpi-call %{buildroot}%{_bindir}/sv1-acpi-call
install -d %{buildroot}%{_datadir}/sv1-acpi-call
cp -a power/acpi_call-src %{buildroot}%{_datadir}/sv1-acpi-call/src
install -D -p -m0644 power/sv1-acpi-call.service %{buildroot}%{sv1_unitdir}/sv1-acpi-call.service
install -D -p -m0644 power/panafanpwrd-ppd.service.d/override.conf \
    %{buildroot}%{sv1_unitdir}/panafanpwrd-ppd.service.d/override.conf
install -d %{buildroot}%{sv1_unitdir}/multi-user.target.wants
ln -s ../sv1-acpi-call.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/sv1-acpi-call.service
ln -s ../sv1-fan-curve.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/sv1-fan-curve.service

install -d %{buildroot}%{_libexecdir}/sv1-power
install -m0644 power/panafanpwr/src/*.py %{buildroot}%{_libexecdir}/sv1-power/
for name in panafanpwr panafanpwrd; do
    cat > %{buildroot}%{_bindir}/$name <<EOF
#!/bin/sh
exec /usr/bin/python3 %{_libexecdir}/sv1-power/$name.py "\$@"
EOF
    chmod 0755 %{buildroot}%{_bindir}/$name
done
for unit in panafanpwrd.socket panafanpwrd-ppd.service panafanpwrd-resume.service; do
    sed 's|@PREFIX@|%{_prefix}|g' power/panafanpwr/systemd/$unit \
        > %{buildroot}%{sv1_unitdir}/$unit
done
install -D -p -m0644 power/panafanpwr/conf/panafanpwrd.conf %{buildroot}%{_sysconfdir}/panafanpwrd.conf
ln -s ../panafanpwrd-ppd.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/panafanpwrd-ppd.service
install -d %{buildroot}%{sv1_unitdir}/sockets.target.wants
ln -s ../panafanpwrd.socket %{buildroot}%{sv1_unitdir}/sockets.target.wants/panafanpwrd.socket
install -d %{buildroot}%{sv1_unitdir}/sleep.target.wants
ln -s ../panafanpwrd-resume.service %{buildroot}%{sv1_unitdir}/sleep.target.wants/panafanpwrd-resume.service

%files
%license %{_datadir}/licenses/%{name}/LICENSE.*
%doc README.md
%{_bindir}/sv1-wheelpad
%{_bindir}/sv1-keyboard-layout
%{sv1_unitdir}/sv1-keyboard-apply.service
%{sv1_unitdir}/sv1-keyboard-apply.path
%{sv1_unitdir}/paths.target.wants/sv1-keyboard-apply.path
%{_bindir}/sv1-sync-config
%{_bindir}/sv1-fan-calibrate
%{_bindir}/sv1-fan-curve
%config(noreplace) %{_sysconfdir}/sv1-fan-curve.conf
%{sv1_unitdir}/sv1-fan-curve.service
%{sv1_unitdir}/multi-user.target.wants/sv1-fan-curve.service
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
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1keyboard.so
%{_datadir}/applications/kcm_sv1keyboard.desktop
%{_bindir}/panafanpwr
%{_bindir}/panafanpwrd
%{_libexecdir}/sv1-power/panafanpwr.py
%{_libexecdir}/sv1-power/panafanpwrd.py
%{_bindir}/sv1-acpi-call
%{_datadir}/sv1-acpi-call/src/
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

%changelog
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-20
- Profile-aware fan curve with per-mode minimum speed
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-19
- Default to firmware silent fan curve; custom curve is opt-in
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-18
- Add temperature-to-fan-speed curve service
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-17
- Bake fan noise measurement results into the calibration tool
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-16
- Add one-shot microphone fan-noise calibration tool
- Balanced profile uses eco power limit with cool fan curve
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-15
- Replace polkit helper with root path unit; fix legacy sync service path
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-14
- Place SV1 keyboard KCM under the Keyboard category
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-13
- Move JP106 keyboard option into its own KCM page
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-12
- Add internal-keyboard JP106 remap option (evdev:atkbd only)
* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-11
- Fix packaged acpi_call loader, licenses, clean-clone build, drop old daemon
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
