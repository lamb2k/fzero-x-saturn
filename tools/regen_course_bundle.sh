#!/bin/sh
# Regenerate the course select bundle (generated/courses/select) for EVERY course of the tree's catalogue, from the tree root.
# The gate's `regenerate` list used to run tools/course_bundle.py with no arguments, which bundles only the six shipped courses;
# a base-tree switch that found the receipt stale then wrote a six-course bundle over the 25-course one (2026-12-10 trap).
# The same course list is what the modes bundles in the baked stages (host/int-prep5/bun5.sh) use.
set -eu
courses=$(python3 -c "import sys; sys.path.insert(0, 'tools'); import course_catalog as c; print(' '.join(c.COURSES))")
# shellcheck disable=SC2086
exec python3 tools/course_bundle.py $courses
