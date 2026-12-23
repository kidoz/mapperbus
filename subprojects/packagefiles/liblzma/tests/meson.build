liblzma_tests = [
  'test_block_header',
  'test_check',
  'test_filter_flags',
  'test_filter_str',
  'test_index',
  'test_index_hash',
  'test_stream_flags',
  'test_stream_buffer_decode',
  'test_stream_buffer_encode',
  'test_raw',
  'test_vli',
  'test_bcj_exact_size',
  'test_alone_decoder',
  'test_memlimit',
]

if have_threads
  liblzma_tests += 'test_hardware'
  liblzma_tests += 'test_stream_encoder_mt'
endif

if get_option('microlzma_encoder') or get_option('microlzma_decoder')
  liblzma_tests += 'test_microlzma'
endif

if get_option('lzip_decoder')
  liblzma_tests += 'test_lzip_decoder'
endif

tinc = [
  include_directories('../src/common'),
  include_directories('../src/liblzma'),
  confinc,
]

foreach t : liblzma_tests
  test_exe = executable(
    t,
    '@0@.c'.format(t),
    c_args: '-DHAVE_CONFIG_H',
    include_directories: tinc,
    dependencies: lzma_dep,
    build_by_default: false,
  )
  test(
    t,
    test_exe,
    env: ['srcdir=@0@'.format(meson.current_source_dir())],
  )
endforeach
