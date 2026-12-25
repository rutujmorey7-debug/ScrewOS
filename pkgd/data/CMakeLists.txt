install(FILES org.screwos.PackageManager.conf DESTINATION share/dbus-1/system.d)
install(FILES org.screwos.PackageManager.service DESTINATION share/dbus-1/system-services)
install(FILES screw-pkgd.service DESTINATION lib/systemd/system)
install(FILES org.screwos.packagemanager.policy DESTINATION share/polkit-1/actions)
