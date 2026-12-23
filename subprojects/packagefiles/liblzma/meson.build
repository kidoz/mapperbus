# liblzma is what upstream uses for their pkg-config name.
# This is a project-maintained Meson port of the xz 5.8.5 source tree,
# derived from the WrapDB liblzma_5.2.12-3 Meson packaging and updated to
# the xz 5.8.5 source layout and feature checks.
project(
  'liblzma',
  'c',
  version: '5.8.5',
  license: '0BSD',
  meson_version: '>=0.56.0',
)

add_project_arguments(
  '-D_GNU_SOURCE',
  language: 'c',
)

cc = meson.get_compiler('c')
cdata = configuration_data()

simple_filters = [
  'x86',
  'powerpc',
  'ia64',
  'arm',
  'armthumb',
  'arm64',
  'sparc',
  'riscv',
]

# Option consistency requirements matching upstream CMake.
if get_option('encoder_lzma2') and not get_option('encoder_lzma1')
  error('LZMA2 encoder requires the LZMA1 encoder')
endif
if get_option('decoder_lzma2') and not get_option('decoder_lzma1')
  error('LZMA2 decoder requires the LZMA1 decoder')
endif
if get_option('microlzma_encoder') and not get_option('encoder_lzma1')
  error('MicroLZMA encoder requires the LZMA1 encoder')
endif
if get_option('microlzma_decoder') and not get_option('decoder_lzma1')
  error('MicroLZMA decoder requires the LZMA1 decoder')
endif
if get_option('lzip_decoder') and not get_option('decoder_lzma1')
  error('lzip decoder requires the LZMA1 decoder')
endif

check_headers = [
  'byteswap.h',
  'CommonCrypto/CommonDigest.h',
  'cpuid.h',
  'dlfcn.h',
  'fcntl.h',
  'getopt.h',
  'inttypes.h',
  'limits.h',
  'memory.h',
  'minix/config.h',
  'minix/sha2.h',
  'sha256.h',
  'sha2.h',
  'stdbool.h',
  'stdint.h',
  'stdio.h',
  'stdlib.h',
  'string.h',
  'strings.h',
  'sys/byteorder.h',
  'sys/cdefs.h',
  'sys/endian.h',
  'sys/param.h',
  'sys/stat.h',
  'sys/time.h',
  'sys/types.h',
  'unistd.h',
  'wchar.h',
]

foreach h : check_headers
  if cc.has_header(h)
    cdata.set('HAVE_@0@'.format(h.underscorify().to_upper()), 1)
  endif
endforeach

macros = {
  'bswap_16': 'byteswap.h',
  'bswap_32': 'byteswap.h',
  'bswap_64': 'byteswap.h',
}

foreach m, h : macros
  if cc.has_header_symbol(h, m)
    cdata.set('HAVE_@0@'.format(m.underscorify().to_upper()), 1)
  endif
endforeach

if cc.compiles(
  'int main(void) { __builtin_bswap16(1); __builtin_bswap32(1); __builtin_bswap64(1); return 0; }',
)
  cdata.set('HAVE___BUILTIN_BSWAPXX', 1)
endif

if cc.compiles(
  'int main(void) { __builtin_assume_aligned("", 1); return 0; }',
)
  cdata.set('HAVE___BUILTIN_ASSUME_ALIGNED', 1)
endif

if cc.has_function('clock_gettime', prefix: '#include <time.h>')
  cdata.set('HAVE_CLOCK_GETTIME', 1)
endif

if cc.has_function('mbrtowc', prefix: '#include <wchar.h>')
  cdata.set('HAVE_MBRTOWC', 1)
endif

if cc.has_function('wcwidth', prefix: '#include <wchar.h>')
  cdata.set('HAVE_WCWIDTH', 1)
endif

if cc.has_function('vasprintf', prefix: '#include <stdio.h>')
  cdata.set('HAVE_VASPRINTF', 1)
endif

if cc.has_function('posix_fadvise', prefix: '#include <fcntl.h>')
  cdata.set('HAVE_POSIX_FADVISE', 1)
endif

foreach f : ['_futime', 'futimens', 'futimes', 'futimesat', 'getopt_long', 'utime']
  if cc.has_function(f)
    cdata.set('HAVE_@0@'.format(f.underscorify().to_upper()), 1)
  endif
endforeach

if cc.has_header_symbol(
  'errno.h',
  'program_invocation_name',
  args: ['-D_GNU_SOURCE'],
)
  cdata.set('HAVE_PROGRAM_INVOCATION_NAME', 1)
endif

if host_machine.system() != 'windows' and cc.has_header_symbol(
  'time.h',
  'CLOCK_MONOTONIC',
  args: ['-D_GNU_SOURCE'],
)
  cdata.set('HAVE_CLOCK_MONOTONIC', 1)
endif

if cc.sizeof('long') == 4 and host_machine.system() != 'windows'
  cdata.set('_FILE_OFFSET_BITS', 64)
endif

cdata.set('SIZEOF_SIZE_T', cc.sizeof('size_t'))

thread_dep = dependency(
  'threads',
  required: get_option('threads'),
)
have_threads = thread_dep.found()

if have_threads
  if host_machine.system() == 'windows'
    cdata.set('MYTHREAD_VISTA', 1)
  else
    cdata.set('MYTHREAD_POSIX', 1)
  endif

  if cdata.has('HAVE_CLOCK_MONOTONIC') and cc.has_function(
    'pthread_condattr_setclock',
    prefix: '#include <pthread.h>',
    dependencies: thread_dep,
  )
    cdata.set('HAVE_PTHREAD_CONDATTR_SETCLOCK', 1)
  endif

  if cc.compiles(
    '#include <pthread.h>\nint main(void) { int i = PTHREAD_PRIO_INHERIT; return i; }',
    dependencies: thread_dep,
  )
    cdata.set('HAVE_PTHREAD_PRIO_INHERIT', 1)
  endif
endif

if cc.has_function_attribute('constructor')
  cdata.set('HAVE_FUNC_ATTRIBUTE_CONSTRUCTOR', 1)
endif

cdata.set10(
  'HAVE_VISIBILITY',
  cc.has_function_attribute('visibility') and get_option('default_library') != 'static',
)
cdata.set10('HAVE__BOOL', cc.has_type('_Bool'))

# Platform CPU-core and physical-memory detection, mirroring the xz
# tuklib_cpucores and tuklib_physmem checks.
if host_machine.system() != 'windows' and host_machine.system() != 'cygwin'
  if cc.compiles(
    '''#include <sched.h>
int main(void) {
  cpu_set_t cpu_mask;
  sched_getaffinity(0, sizeof(cpu_mask), &cpu_mask);
  return CPU_COUNT(&cpu_mask);
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_CPUCORES_SCHED_GETAFFINITY', 1)
  elif cc.compiles(
    '''#include <sys/param.h>
#include <sys/cpuset.h>
int main(void) {
  cpuset_t set;
  cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1,
                     sizeof(set), &set);
  return 0;
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_CPUCORES_CPUSET', 1)
  elif cc.compiles(
    '''#include <sys/param.h>
#include <sys/sysctl.h>
int main(void) {
#ifdef HW_NCPUONLINE
  int name[2] = { CTL_HW, HW_NCPUONLINE };
#else
  int name[2] = { CTL_HW, HW_NCPU };
#endif
  int cpus;
  size_t cpus_size = sizeof(cpus);
  sysctl(name, 2, &cpus, &cpus_size, NULL, 0);
  return 0;
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_CPUCORES_SYSCTL', 1)
  elif cc.compiles(
    '''#include <unistd.h>
int main(void) {
#ifdef _SC_NPROCESSORS_ONLN
  long i = sysconf(_SC_NPROCESSORS_ONLN);
#else
  long i = sysconf(_SC_NPROC_ONLN);
#endif
  (void)i;
  return 0;
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_CPUCORES_SYSCONF', 1)
  endif

  if cc.compiles(
    '''#include <unistd.h>
int main(void) {
  long pagesize = sysconf(_SC_PAGESIZE);
  long pages = sysconf(_SC_PHYS_PAGES);
  (void)pagesize;
  (void)pages;
  return 0;
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_PHYSMEM_SYSCONF', 1)
  elif cc.compiles(
    '''#include <sys/param.h>
#include <sys/sysctl.h>
int main(void) {
  int name[2] = { CTL_HW, HW_PHYSMEM };
  unsigned long mem;
  size_t mem_ptr_size = sizeof(mem);
  sysctl(name, 2, &mem, &mem_ptr_size, NULL, 0);
  return 0;
}''',
    args: ['-D_GNU_SOURCE'],
  )
    cdata.set('TUKLIB_PHYSMEM_SYSCTL', 1)
  endif
endif

# The upstream build assumes fast unaligned access is available on the
# architectures listed here.
if host_machine.cpu_family() in [
  'x86',
  'x86_64',
  'aarch64',
  'arm',
  'ppc',
  'ppc64',
  'riscv64',
  'loongarch64',
]
  cdata.set('TUKLIB_FAST_UNALIGNED_ACCESS', 1)
endif

# CRC and SIMD feature checks.
# has_header() only preprocesses, so compile-check immintrin.h: some
# toolchains ship the header on non-x86 targets with an #error guard.
if cc.compiles('#include <immintrin.h>\nint main(void) { return 0; }')
  cdata.set('HAVE_IMMINTRIN_H', 1)
endif

if cdata.has('HAVE_IMMINTRIN_H')
  if cc.compiles(
    '''#include <immintrin.h>
int main(void) {
  __m128i x = { 0 };
  _mm_movemask_epi8(x);
  return 0;
}''',
  )
    cdata.set('HAVE__MM_MOVEMASK_EPI8', 1)
  endif

  if cc.compiles(
    '''#include <immintrin.h>
#if defined(__e2k__) && __iset__ < 6
#  error
#endif
#if (defined(__GNUC__) || defined(__clang__)) && !defined(__EDG__)
__attribute__((__target__("ssse3,sse4.1,pclmul")))
#endif
int main(void) {
  __m128i a = _mm_set_epi64x(1, 2);
  a = _mm_clmulepi64_si128(a, a, 0);
  return 0;
}''',
  )
    cdata.set('HAVE_USABLE_CLMUL', 1)
  endif
endif

if cc.compiles(
  '''#include <stdint.h>
#ifndef _MSC_VER
#include <arm_acle.h>
#endif
#if (defined(__GNUC__) || defined(__clang__)) && !defined(__EDG__)
__attribute__((__target__("+crc")))
#endif
int main(void) {
  return __crc32d(1, 2) != 0;
}''',
)
  cdata.set('HAVE_ARM64_CRC32', 1)

  if cc.has_function('getauxval', prefix: '#include <sys/auxv.h>')
    cdata.set('HAVE_GETAUXVAL', 1)
    if cc.has_header_symbol('sys/auxv.h', 'HWCAP_CRC32')
      cdata.set('HAVE_HWCAP_CRC32', 1)
    endif
  endif

  if cc.has_function('elf_aux_info', prefix: '#include <sys/auxv.h>')
    cdata.set('HAVE_ELF_AUX_INFO', 1)
  endif

  if cc.has_function('sysctlbyname', prefix: '#include <sys/sysctl.h>')
    cdata.set('HAVE_SYSCTLBYNAME', 1)
  endif
endif

if cc.compiles(
  '''#if !(defined(__loongarch__) && __loongarch_grlen >= 64)
#  error
#endif
#include <larchintrin.h>
int main(void) {
  return __crc_w_w_w(1, 2);
}''',
)
  cdata.set('HAVE_LOONGARCH_CRC32', 1)
endif

# Encoder and decoder feature definitions.
have_encoders = false
foreach f : ['lzma1', 'lzma2', 'delta'] + simple_filters
  if get_option('encoder_' + f)
    cdata.set('HAVE_ENCODER_@0@'.format(f.to_upper()), 1)
    have_encoders = true
  endif
endforeach
if have_encoders
  cdata.set('HAVE_ENCODERS', 1)
endif

have_decoders = false
foreach f : ['lzma1', 'lzma2', 'delta'] + simple_filters
  if get_option('decoder_' + f)
    cdata.set('HAVE_DECODER_@0@'.format(f.to_upper()), 1)
    have_decoders = true
  endif
endforeach
if have_decoders
  cdata.set('HAVE_DECODERS', 1)
endif

if get_option('encoder_lzma1')
  foreach mf : ['BT2', 'BT3', 'BT4', 'HC3', 'HC4']
    cdata.set('HAVE_MF_@0@'.format(mf), 1)
  endforeach
endif

if get_option('lzip_decoder')
  cdata.set('HAVE_LZIP_DECODER', 1)
endif

if get_option('b_ndebug') == 'true'
  cdata.set('NDEBUG', 1)
endif

cdata.set('ASSUME_RAM', 128)
cdata.set('HAVE_CHECK_CRC32', 1)
cdata.set('HAVE_CHECK_CRC64', 1)
cdata.set('HAVE_CHECK_SHA256', 1)
cdata.set('STDC_HEADERS', 1)

if host_machine.endian() == 'big'
  cdata.set('WORDS_BIGENDIAN', 1)
endif

cdata.set('_ALL_SOURCE', 1)
cdata.set('_DARWIN_C_SOURCE', 1)
cdata.set('__EXTENSIONS__', 1)
cdata.set('_GNU_SOURCE', 1)
cdata.set('_HPUX_ALT_XOPEN_SOCKET_API', 1)
cdata.set('_NETBSD_SOURCE', 1)
cdata.set('_OPENBSD_SOURCE', 1)
cdata.set('_POSIX_PTHREAD_SEMANTICS', 1)
cdata.set('__STDC_WANT_IEC_60559_ATTRIBS_EXT__', 1)
cdata.set('__STDC_WANT_IEC_60559_BFP_EXT__', 1)
cdata.set('__STDC_WANT_IEC_60559_DFP_EXT__', 1)
cdata.set('__STDC_WANT_IEC_60559_FUNCS_EXT__', 1)
cdata.set('__STDC_WANT_IEC_60559_TYPES_EXT__', 1)
cdata.set('__STDC_WANT_LIB_EXT2__', 1)
cdata.set('__STDC_WANT_MATH_SPEC_FUNCS__', 1)
cdata.set('_TANDEM_SOURCE', 1)

cdata.set_quoted('PACKAGE', 'xz')
cdata.set_quoted('PACKAGE_TARNAME', 'xz')
cdata.set_quoted('VERSION', meson.project_version())
cdata.set_quoted('PACKAGE_VERSION', meson.project_version())
cdata.set_quoted('PACKAGE_NAME', 'XZ Utils')
cdata.set_quoted(
  'PACKAGE_STRING',
  'XZ Utils @0@'.format(meson.project_version()),
)
cdata.set_quoted('PACKAGE_URL', 'https://tukaani.org/xz/')
cdata.set_quoted('PACKAGE_BUGREPORT', 'xz@tukaani.org')

largs = []
if host_machine.system() == 'linux'
  largs += cc.get_supported_link_arguments(
    '-Wl,--version-script,@0@/src/liblzma/liblzma_linux.map'.format(
      meson.current_source_dir(),
    ),
  )
elif host_machine.system() == 'freebsd'
  largs += cc.get_supported_link_arguments(
    '-Wl,--version-script,@0@/src/liblzma/liblzma_generic.map'.format(
      meson.current_source_dir(),
    ),
  )
endif

configure_file(
  input: 'config.h.meson',
  output: 'config.h',
  configuration: cdata,
)

confinc = include_directories('.')
subdir('src')
subdir('tests')
