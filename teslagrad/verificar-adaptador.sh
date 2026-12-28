#!/bin/bash
cd -- "$(dirname -- "$0")" || exit 2
sha256sum -c --quiet archivos.sha256
