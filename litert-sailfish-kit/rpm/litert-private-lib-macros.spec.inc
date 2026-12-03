# Add to the >> macros section of rpm/<app>.spec.
# Keeps the vendored LiteRT runtime private to the app instead of creating a
# public RPM Provides/Requires that Harbour validation will reject.
%define __provides_exclude_from ^/usr/share/%{name}/lib/.*\.so$
%define __requires_exclude ^libLiteRt\.so.*$
