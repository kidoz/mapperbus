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

liblzma_sources = files(
  '../common/tuklib_cgroup.c',
  '../common/tuklib_physmem.c',
  'check/check.c',
  'check/crc32_fast.c',
  'check/crc64_fast.c',
  'check/sha256.c',
  'common/block_util.c',
  'common/common.c',
  'common/easy_preset.c',
  'common/filter_common.c',
  'common/hardware_physmem.c',
  'common/index.c',
  'common/stream_flags_common.c',
  'common/string_conversion.c',
  'common/vli_size.c',
)

if have_threads
  liblzma_sources += files(
    '../common/tuklib_cpucores.c',
    'common/hardware_cputhreads.c',
    'common/outqueue.c',
  )
endif

have_simple_encoders = false
foreach f : simple_filters
  if get_option('encoder_' + f)
    have_simple_encoders = true
  endif
endforeach

if have_encoders
  liblzma_sources += files(
    'common/alone_encoder.c',
    'common/block_buffer_encoder.c',
    'common/block_encoder.c',
    'common/block_header_encoder.c',
    'common/easy_buffer_encoder.c',
    'common/easy_encoder.c',
    'common/easy_encoder_memusage.c',
    'common/filter_buffer_encoder.c',
    'common/filter_encoder.c',
    'common/filter_flags_encoder.c',
    'common/index_encoder.c',
    'common/stream_buffer_encoder.c',
    'common/stream_encoder.c',
    'common/stream_flags_encoder.c',
    'common/vli_encoder.c',
  )

  if have_threads
    liblzma_sources += files('common/stream_encoder_mt.c')
  endif

  if get_option('microlzma_encoder')
    liblzma_sources += files('common/microlzma_encoder.c')
  endif

  if have_simple_encoders
    liblzma_sources += files('simple/simple_encoder.c')
  endif

  if get_option('encoder_lzma1')
    liblzma_sources += files(
      'lz/lz_encoder.c',
      'lz/lz_encoder_mf.c',
      'lzma/fastpos_table.c',
      'lzma/lzma_encoder.c',
      'lzma/lzma_encoder_optimum_fast.c',
      'lzma/lzma_encoder_optimum_normal.c',
      'rangecoder/price_table.c',
    )
  endif

  if get_option('encoder_lzma2')
    liblzma_sources += files('lzma/lzma2_encoder.c')
  endif

  if get_option('encoder_delta')
    liblzma_sources += files('delta/delta_encoder.c')
  endif
endif

have_simple_decoders = false
foreach f : simple_filters
  if get_option('decoder_' + f)
    have_simple_decoders = true
  endif
endforeach

if have_decoders
  liblzma_sources += files(
    'common/alone_decoder.c',
    'common/auto_decoder.c',
    'common/block_buffer_decoder.c',
    'common/block_decoder.c',
    'common/block_header_decoder.c',
    'common/easy_decoder_memusage.c',
    'common/file_info.c',
    'common/filter_buffer_decoder.c',
    'common/filter_decoder.c',
    'common/filter_flags_decoder.c',
    'common/index_decoder.c',
    'common/index_hash.c',
    'common/stream_buffer_decoder.c',
    'common/stream_decoder.c',
    'common/stream_flags_decoder.c',
    'common/vli_decoder.c',
  )

  if have_threads
    liblzma_sources += files('common/stream_decoder_mt.c')
  endif

  if get_option('microlzma_decoder')
    liblzma_sources += files('common/microlzma_decoder.c')
  endif

  if get_option('lzip_decoder')
    liblzma_sources += files('common/lzip_decoder.c')
  endif

  if have_simple_decoders
    liblzma_sources += files('simple/simple_decoder.c')
  endif

  if get_option('decoder_lzma1')
    liblzma_sources += files(
      'lz/lz_decoder.c',
      'lzma/lzma_decoder.c',
    )
  endif

  if get_option('decoder_lzma2')
    liblzma_sources += files('lzma/lzma2_decoder.c')
  endif

  if get_option('decoder_delta')
    liblzma_sources += files('delta/delta_decoder.c')
  endif
endif

if get_option('encoder_lzma1') or get_option('decoder_lzma1')
  liblzma_sources += files('lzma/lzma_encoder_presets.c')
endif

if get_option('encoder_delta') or get_option('decoder_delta')
  liblzma_sources += files('delta/delta_common.c')
endif

if have_simple_encoders or have_simple_decoders
  liblzma_sources += files('simple/simple_coder.c')
endif

foreach f : simple_filters
  if get_option('encoder_' + f) or get_option('decoder_' + f)
    liblzma_sources += files('simple/@0@.c'.format(f))
  endif
endforeach

api = ['-DHAVE_CONFIG_H', '-DTUKLIB_SYMBOL_PREFIX=lzma_']
if host_machine.system() == 'windows' and get_option('default_library') != 'static'
  api += '-DDLL_EXPORT'
endif

lzmainc = include_directories(
  'api',
  'common',
  'check',
  'lz',
  'rangecoder',
  'lzma',
  'delta',
  'simple',
  '../common',
)

liblzma = library(
  'lzma',
  liblzma_sources,
  gnu_symbol_visibility: 'hidden',
  include_directories: [confinc, lzmainc],
  dependencies: [thread_dep],
  c_args: api,
  link_args: largs,
  install: true,
)

api = []
if host_machine.system() == 'windows' and get_option('default_library') == 'static'
  api += '-DLZMA_API_STATIC'
endif

lzma_dep = declare_dependency(
  compile_args: api,
  link_with: liblzma,
  include_directories: include_directories('api'),
  dependencies: [thread_dep],
)
