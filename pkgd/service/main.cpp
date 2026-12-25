// screw-pkgd: system D-Bus service (root). Started on demand by D-Bus activation; exits when idle.
#include <QCoreApplication>
#include <QDBusConnection>
#include <cstdio>

#include "package_service.h"

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  if (argc > 1) {
    std::fprintf(stderr, "screw-pkgd takes no arguments; it is started by D-Bus.\n");
    return 2;
  }
  QDBusConnection bus = QDBusConnection::systemBus();
  if (!bus.isConnected()) {
    std::fprintf(stderr, "screw-pkgd: cannot connect to the system bus\n");
    return 1;
  }
  screw::pkg::PolkitAuthorizer auth(bus);
  screw::pkg::PackageService svc(bus, &auth);
  QString err;
  if (!svc.registerOnBus(&err)) {
    std::fprintf(stderr, "screw-pkgd: cannot register on the bus: %s\n", qPrintable(err));
    return 1;
  }
  return app.exec();
}
