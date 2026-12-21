project(
  'my_safe_cpp_project',
  'cpp',
  version: '0.1.0',
  meson_version: '>=1.3.0',
  default_options: [
    'cpp_std=c++26',
    'warning_level=3',  # -Wall -Wextra -Wpedantic
    'werror=true',
    'buildtype=debugoptimized',
  ],
)

cpp = meson.get_compiler('cpp')

strict_gcc_flags = [
  '-Wconversion',
  '-Wsign-conversion',
  '-Wdouble-promotion',
  '-Wnon-virtual-dtor',
  '-Woverloaded-virtual',
  '-Wsuggest-override',
  '-Wshadow',
  '-Wold-style-cast',
  '-Wcast-align',
  '-Wcast-qual',
  '-Wunused',
  '-Wformat=2',
  '-Wnull-dereference',
  '-Wmisleading-indentation',
  '-Wduplicated-cond',
  '-Wduplicated-branches',
  '-Wlogical-op',
  '-Wuseless-cast',
  '-Wswitch-enum',
  '-Wdangling-pointer=2',
  '-fstack-protector-strong',
  '-D_GLIBCXX_ASSERTIONS',
]

if get_option('buildtype') == 'debug'
  strict_gcc_flags += ['-ftrivial-auto-var-init=pattern']
else
  strict_gcc_flags += ['-ftrivial-auto-var-init=zero']
endif

if cpp.get_id() == 'gcc'
  # Fail on a flag GCC doesn't know, so that a typo can't silently disable a check.
  foreach flag : strict_gcc_flags
    if not cpp.has_argument(flag)
      error('GCC does not accept @0@: misspelled, or GCC is too old'.format(flag))
    endif
  endforeach
  project_cpp_args = strict_gcc_flags
else
  warning('This project is tuned for GCC; unsupported flags are left out.')
  project_cpp_args = cpp.get_supported_arguments(strict_gcc_flags)
endif

# FORTIFY needs optimization, and hides errors from the sanitizers. Some distributions'
# GCC turns it on by default, so it is undefined first in either case.
if get_option('b_sanitize') != 'none'
  project_cpp_args += ['-U_FORTIFY_SOURCE']
elif get_option('optimization') in ['2', '3', 's']
  project_cpp_args += ['-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=3']
endif

add_project_arguments(project_cpp_args, language: 'cpp')

# Example library & test
core_lib = static_library(
  'core',
  files('src/core.cpp', 'src/patterns.cpp'),
  include_directories: include_directories('include'),
)

core_dep = declare_dependency(
  link_with: core_lib,
  include_directories: include_directories('include'),
)

unit_tests = executable(
  'unit_tests',
  files('tests/unit_tests.cpp'),
  dependencies: [core_dep],
)
test('unit_tests', unit_tests)
