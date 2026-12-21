# SPDX-License-Identifier: MIT
#
# Built inside the target image so that the Qt/KF6 ABI always matches.

Name:           bazzite-sv1-tweaks
Version:        1.0.0
Release:        33%{?dist}
Summary:        Circular touchpad scrolling for the Panasonic Let's Note SV1
License:        MIT GPL-3.0-or-later
URL:            https://github.com/adam-ikari/sv1-setup
Source0:        %{name}-%{version}.tar.gz

# Fedora 43 does not define these macros; define them explicitly.
%global sv1_userunitdir %{_prefix}/lib/systemd/user
%global sv1_udevrulesdir %{_prefix}/lib/udev/rules.d
%global sv1_unitdir %{_prefix}/lib/systemd/system

BuildRequires:  gcc
BuildRequires:  gcc-c++
BuildRequires:  cargo
BuildRequires:  rust
BuildRequires:  make
BuildRequires:  cmake
BuildRequires:  extra-cmake-modules
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtdeclarative-devel
BuildRequires:  kf6-kcoreaddons-devel
BuildRequires:  kf6-kconfig-devel
BuildRequires:  kf6-kcmutils-devel
BuildRequires:  kf6-ki18n-devel
BuildRequires:  gtk4-devel
BuildRequires:  libadwaita-devel
BuildRequires:  meson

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

%package -n sv1-setup-gnome
Summary:        GNOME settings page for SV1
Requires:       gtk4
Requires:       libadwaita

%description -n sv1-setup-gnome
GTK4/libadwaita settings page for the SV1 touchpad, keyboard and speaker
settings.  It reads and writes the same per-user KConfig files as the KDE
System Settings modules, so both desktops see the same values.

%prep
%setup -q

%build
# The source tree can carry a local build dir (different meson version);
# always configure the GNOME page from scratch.
rm -rf build-gnome
cmake -S kcm -B kcm-build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DKDE_INSTALL_LIBDIR=%{_lib}
cmake --build kcm-build -j%{_smp_build_ncpus}
make -C config sv1-settings-tool CFLAGS="%{optflags}"
meson setup build-gnome \
    --prefix=%{_prefix} \
    --libdir=%{_libdir} \
    --buildtype=release
meson compile -C build-gnome

%install
DESTDIR=%{buildroot} cmake --install kcm-build
DESTDIR=%{buildroot} meson install -C build-gnome --no-rebuild

install -D -m0644 LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.sv1-setup
install -m0644 wheelpad/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.wheelpad-go
install -m0644 power/panafanpwr/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.panafanpwr
install -m0644 power/acpi_call-src/LICENSE %{buildroot}%{_datadir}/licenses/%{name}/LICENSE.acpi-call

install -D -p -m0644 udev/70-sv1-touchpad.rules %{buildroot}%{sv1_udevrulesdir}/70-sv1-touchpad.rules

# wheelpad-go and the KDE settings bridge
install -D -p -m0755 wheelpad/bin/wheelpad-go %{buildroot}%{_libexecdir}/sv1-wheelpad-go
install -D -p -m0755 wheelpad/sv1-wheelpad %{buildroot}%{_bindir}/sv1-wheelpad
install -D -p -m0755 runtime/bin/sv1-keyboard-layout %{buildroot}%{_bindir}/sv1-keyboard-layout
install -D -p -m0755 runtime/bin/jp106-remap %{buildroot}%{_libexecdir}/sv1-jp106-remap
install -D -p -m0644 keyboard/jp106-remap.service %{buildroot}%{sv1_unitdir}/jp106-remap.service
install -D -p -m0644 keyboard/sv1-keyboard-apply.service %{buildroot}%{sv1_unitdir}/sv1-keyboard-apply.service
install -D -p -m0644 keyboard/sv1-keyboard-apply.path %{buildroot}%{sv1_unitdir}/sv1-keyboard-apply.path
install -d %{buildroot}%{sv1_unitdir}/paths.target.wants
ln -s ../sv1-keyboard-apply.path %{buildroot}%{sv1_unitdir}/paths.target.wants/sv1-keyboard-apply.path
install -D -p -m0755 runtime/bin/sv1-sync-config %{buildroot}%{_bindir}/sv1-sync-config
install -D -p -m0755 fan/noise-calibrate.sh %{buildroot}%{_bindir}/sv1-fan-calibrate
install -D -p -m0755 runtime/bin/sv1-fan-curve %{buildroot}%{_bindir}/sv1-fan-curve
install -D -p -m0644 fan/sv1-fan-curve.conf %{buildroot}%{_sysconfdir}/sv1-fan-curve.conf
install -D -p -m0644 fan/sv1-fan-curve.service %{buildroot}%{sv1_unitdir}/sv1-fan-curve.service
install -D -p -m0644 wheelpad/config.toml %{buildroot}%{_sysconfdir}/wheelpad/config.toml

# authFace (same layer): binaries and pinned models are built/downloaded in
# the container; user face templates in /var/lib/face-auth are never touched.
install -D -p -m0755 authface/bin/face-auth %{buildroot}%{_bindir}/face-auth
install -D -p -m0755 authface/bin/face-enroll %{buildroot}%{_bindir}/face-enroll
install -D -p -m0755 authface/bin/face-auth-gtk %{buildroot}%{_bindir}/face-auth-gtk
install -D -p -m0644 authface/data/com.github.pfalkingham.face-auth-gtk.desktop \
    %{buildroot}%{_datadir}/applications/com.github.pfalkingham.face-auth-gtk.desktop
install -D -p -m0644 authface/data/com.github.pfalkingham.face-auth-gtk.svg \
    %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/com.github.pfalkingham.face-auth-gtk.svg
install -D -p -m0644 authface/config/face-auth.toml.example %{buildroot}%{_sysconfdir}/face-auth.toml
install -D -p -m0644 authface/models/w600k_mbf.onnx %{buildroot}%{_datadir}/face-auth/w600k_mbf.onnx
install -D -p -m0644 authface/models/version-slim-320.onnx %{buildroot}%{_datadir}/face-auth/version-slim-320.onnx
install -D -p -m0644 authface/selinux/face-auth.te %{buildroot}%{_datadir}/face-auth/selinux/face_auth.te

# Rust power-state helpers. They invoke each other through /usr/bin, the path
# this package installs, because /usr/local writes do not survive rpm-ostree.
install -D -p -m0755 runtime/bin/bazzite-power-state %{buildroot}%{_bindir}/bazzite-power-state
install -D -p -m0755 runtime/bin/sync-kde-to-logind %{buildroot}%{_bindir}/sync-kde-to-logind
# Recreate the /usr/local compatibility symlinks at boot; the acpid/udev
# events that call them cannot rely on %post (see the note there).
install -D -p -m0644 systemd/sv1-compat.conf \
    %{buildroot}%{_prefix}/lib/tmpfiles.d/sv1-compat.conf

for u in wheelpad.service sv1-config-sync.service sv1-config-sync.path; do
    install -D -p -m0644 wheelpad/$u %{buildroot}%{sv1_userunitdir}/$u
done
install -d %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants
ln -s ../wheelpad.service %{buildroot}%{sv1_userunitdir}/graphical-session.target.wants/wheelpad.service
install -d %{buildroot}%{sv1_userunitdir}/default.target.wants
ln -s ../sv1-config-sync.path %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-config-sync.path

# Speaker-only audio enhancement: WirePlumber smart filter + route gate.
install -D -p -m0755 runtime/bin/sv1-audio-route %{buildroot}%{_bindir}/sv1-audio-route
install -D -p -m0755 config/sv1-settings-tool %{buildroot}%{_libexecdir}/sv1-settings
install -D -p -m0755 audio/sv1-audio-notify %{buildroot}%{_libexecdir}/sv1-audio-notify
install -D -p -m0644 audio/sv1-speaker-eq.conf \
    %{buildroot}%{_datadir}/wireplumber/wireplumber.conf.d/51-sv1-speaker-eq.conf
install -D -p -m0644 audio/90-sv1-audio.rules %{buildroot}%{sv1_udevrulesdir}/90-sv1-audio.rules
install -D -p -m0644 audio/sv1-audio-apply.service %{buildroot}%{sv1_userunitdir}/sv1-audio-apply.service
install -D -p -m0644 audio/sv1-audio.path %{buildroot}%{sv1_userunitdir}/sv1-audio.path
install -D -p -m0644 audio/sv1-audio-route.path %{buildroot}%{sv1_userunitdir}/sv1-audio-route.path
ln -s ../sv1-audio.path %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-audio.path
ln -s ../sv1-audio-route.path \
    %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-audio-route.path
ln -s ../sv1-audio-apply.service \
    %{buildroot}%{sv1_userunitdir}/default.target.wants/sv1-audio-apply.service

# CPU/fan power management: always rebuild the module at boot from vendored
# source, so no kernel-specific binary artifact is needed at build time.
install -D -p -m0755 power/sv1-acpi-call %{buildroot}%{_bindir}/sv1-acpi-call
install -d %{buildroot}%{_datadir}/sv1-acpi-call
cp -a power/acpi_call-src %{buildroot}%{_datadir}/sv1-acpi-call/src
install -D -p -m0644 power/sv1-acpi-call.service %{buildroot}%{sv1_unitdir}/sv1-acpi-call.service
install -D -p -m0755 power/sv1-wakeup %{buildroot}%{_bindir}/sv1-wakeup
install -D -p -m0644 power/sv1-wakeup.service %{buildroot}%{sv1_unitdir}/sv1-wakeup.service
install -D -p -m0755 power/sv1-wakeup.hook \
    %{buildroot}%{_prefix}/lib/systemd/system-sleep/50-sv1-wakeup
install -D -p -m0644 power/panafanpwrd-ppd.service.d/override.conf \
    %{buildroot}%{sv1_unitdir}/panafanpwrd-ppd.service.d/override.conf
install -d %{buildroot}%{sv1_unitdir}/multi-user.target.wants
ln -s ../sv1-acpi-call.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/sv1-acpi-call.service
ln -s ../sv1-wakeup.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/sv1-wakeup.service
ln -s ../sv1-fan-curve.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/sv1-fan-curve.service
ln -s ../jp106-remap.service %{buildroot}%{sv1_unitdir}/multi-user.target.wants/jp106-remap.service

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
%{_libexecdir}/sv1-jp106-remap
%{sv1_unitdir}/jp106-remap.service
%{sv1_unitdir}/multi-user.target.wants/jp106-remap.service
%{sv1_unitdir}/sv1-keyboard-apply.service
%{sv1_unitdir}/sv1-keyboard-apply.path
%{sv1_unitdir}/paths.target.wants/sv1-keyboard-apply.path
%{_bindir}/sv1-sync-config
%{_bindir}/sv1-fan-calibrate
%{_bindir}/sv1-fan-curve
%config(noreplace) %{_sysconfdir}/sv1-fan-curve.conf
%{sv1_unitdir}/sv1-fan-curve.service
%{sv1_unitdir}/multi-user.target.wants/sv1-fan-curve.service
%{_bindir}/bazzite-power-state
%{_bindir}/sync-kde-to-logind
%{_prefix}/lib/tmpfiles.d/sv1-compat.conf
%{_libexecdir}/sv1-wheelpad-go
%config(noreplace) %{_sysconfdir}/wheelpad/config.toml
%{_bindir}/face-auth
%{_bindir}/face-enroll
%{_bindir}/face-auth-gtk
%{_datadir}/applications/com.github.pfalkingham.face-auth-gtk.desktop
%{_datadir}/icons/hicolor/scalable/apps/com.github.pfalkingham.face-auth-gtk.svg
%config(noreplace) %{_sysconfdir}/face-auth.toml
%{_datadir}/face-auth/w600k_mbf.onnx
%{_datadir}/face-auth/version-slim-320.onnx
%{_datadir}/face-auth/selinux/face_auth.te
%{sv1_userunitdir}/wheelpad.service
%{sv1_userunitdir}/sv1-config-sync.service
%{sv1_userunitdir}/sv1-config-sync.path
%{sv1_userunitdir}/graphical-session.target.wants/wheelpad.service
%{sv1_userunitdir}/default.target.wants/sv1-config-sync.path
%{_bindir}/sv1-audio-route
%{_libexecdir}/sv1-settings
%{_libexecdir}/sv1-audio-notify
%{_datadir}/wireplumber/wireplumber.conf.d/51-sv1-speaker-eq.conf
%{sv1_udevrulesdir}/90-sv1-audio.rules
%{sv1_userunitdir}/sv1-audio-apply.service
%{sv1_userunitdir}/sv1-audio.path
%{sv1_userunitdir}/sv1-audio-route.path
%{sv1_userunitdir}/default.target.wants/sv1-audio.path
%{sv1_userunitdir}/default.target.wants/sv1-audio-route.path
%{sv1_userunitdir}/default.target.wants/sv1-audio-apply.service
%{sv1_udevrulesdir}/70-sv1-touchpad.rules
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1touchpad.so
%{_datadir}/applications/kcm_sv1touchpad.desktop
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1keyboard.so
%{_datadir}/applications/kcm_sv1keyboard.desktop
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1audio.so
%{_datadir}/applications/kcm_sv1audio.desktop
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_sv1face.so
%{_datadir}/applications/kcm_sv1face.desktop
%{_bindir}/panafanpwr
%{_bindir}/panafanpwrd
%{_libexecdir}/sv1-power/panafanpwr.py
%{_libexecdir}/sv1-power/panafanpwrd.py
%{_bindir}/sv1-acpi-call
%{_bindir}/sv1-wakeup
%{sv1_unitdir}/sv1-wakeup.service
%{sv1_unitdir}/multi-user.target.wants/sv1-wakeup.service
%{_prefix}/lib/systemd/system-sleep/50-sv1-wakeup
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

%files -n sv1-setup-gnome
%license LICENSE
%{_bindir}/sv1-setup-gtk
%{_datadir}/applications/io.github.sv1setup.Sv1Setup.desktop
%{_datadir}/icons/hicolor/scalable/apps/io.github.sv1setup.Sv1Setup.svg

%post
# rpm-ostree discards scriptlet writes under /var, and /usr/local is a symlink
# to /var/usrlocal, so compatibility symlinks there never survive. Point PAM
# straight at /usr/bin instead, and migrate installs that still use the old
# /usr/local path.
for service in sudo kde; do
    conf="/etc/pam.d/$service"
    [ -f "$conf" ] || continue
    if grep -q 'pam_exec\.so.*face-auth' "$conf"; then
        sed -i 's#pam_exec\.so quiet /usr/local/bin/face-auth#pam_exec.so quiet /usr/bin/face-auth#' "$conf"
    else
        cp -a "$conf" "$conf.face-auth.bak" 2>/dev/null || true
        sed -i '/^#.*PAM-1.0/a auth       sufficient  pam_exec.so quiet /usr/bin/face-auth' "$conf"
    fi
done

# /etc/face-auth.toml is %config(noreplace), so an upgrade keeps the old copy
# where the model paths were commented out and fell back to /usr/local. Pin
# them to the /usr/share location this package actually owns.
face_conf=/etc/face-auth.toml
if [ -f "$face_conf" ]; then
    grep -q '^model_path' "$face_conf" || \
        echo 'model_path = "/usr/share/face-auth/w600k_mbf.onnx"' >> "$face_conf"
    grep -q '^detector_model_path' "$face_conf" || \
        echo 'detector_model_path = "/usr/share/face-auth/version-slim-320.onnx"' >> "$face_conf"
fi
exit 0

%postun
for service in sudo kde; do
    conf="/etc/pam.d/$service"
    [ -f "$conf" ] && sed -i '/pam_exec\.so.*face-auth/d' "$conf"
done
exit 0

%changelog
* Mon Dec 21 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-33
- Replace EasyEffects with a speaker-only WirePlumber smart filter and a
  route gate; add the one-switch audio settings page

* Mon Dec 21 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-32
- Ship the GNOME settings page as the sv1-setup-gnome subpackage

* Tue Dec 01 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-31
- Fix the uinput _IOC size shift so the JIS 106 keyboard remap starts again
- Point face-auth PAM and the power-state helpers at /usr/bin
- Give the system face-auth config explicit /usr/share model paths, and migrate
  the noreplace config of existing installs
- Recreate /usr/local compatibility symlinks at boot via tmpfiles.d so the
  power lid/AC/display events keep re-evaluating state

* Tue Dec 01 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-30
- Add a KDE System Settings page for face unlock (enroll, test, advanced)

* Tue Dec 01 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-29
- Ship the authFace GTK settings application and desktop entry

* Tue Dec 01 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-28
- Wake from s2idle with the internal keyboard; never with lid or USB
- Re-apply the wake policy before every suspend, not only at boot

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-27
- Install binaries under /usr with /usr/local compatibility symlinks

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-26
- Move authFace file list entries into %files section

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-25
- Use a local build cache for the pinned face recognition model

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-24
- Stage face detector model locally so builds do not depend on raw.githubusercontent

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-23
- Include authFace binaries and pinned models in the same system layer

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-22
- Move audio and power file list entries into %files section

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-21
- Fix RPM install ordering; declare EasyEffects as layer dependency

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-20
- Restore existing external display detection; keep unit test fixes

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-19
- Fix external display detection in Rust power state; repair unit tests

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-18
- Fix ioctl request type for glibc builds

* Sun Nov 29 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-17
- Rewrite all self-developed runtime helpers in Rust; add SV1 speaker preset

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-16
- Remove custom auto brightness daemon, KCM, config bridge and documentation

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-15
- Replace auto brightness Go daemon with memory-safe pure-std Rust binary

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-14
- Smooth auto brightness with 2s sensor sampling and 20Hz smoothstep rendering

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-13
- Fix brightness KCM QStringLiteral compile error

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-12
- Add ambient-light automatic brightness daemon and KCM page

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-11
- Build Go helpers in the RPM container instead of committing binaries

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-10
- Replace fan curve and config sync shell scripts with static Go binaries

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-9
- Optimize fan loop, config sync, power state, acpi build and input batching

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-8
- Document yen-to-dollar mapping in keyboard KCM

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-7
- Map yen key to dollar; restore useful keyboard mapping hints

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-6
- Rebuild with simplified keyboard KCM text

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-5
- Simplify keyboard KCM description

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-4
- Cool promptly using hotter of core/skin; prevent thermal throttling

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-3
- Paste yen via Wayland clipboard instead of Ctrl+Shift+U Unicode input

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-2
- Ship the JIS keycap remapper in the system layer; update keyboard KCM text

* Sat Nov 28 2026 sv1-setup <sv1-setup@localhost> - 1.0.0-1
- Renamed package to bazzite-sv1-tweaks (touchpad, keyboard, power and fan)
