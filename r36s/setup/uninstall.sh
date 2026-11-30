#!/bin/sh
# Takes our lines out of the vendor menu's files again (see install.sh).
exec sh "$(dirname "$0")/install.sh" -u
