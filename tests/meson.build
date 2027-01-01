catch2_dep = dependency('catch2-with-main', fallback : ['catch2', 'catch2_with_main_dep'])

# Catch2 expands __COUNTER__ in user translation units. Clang 22 diagnoses
# this longstanding extension under -Wpedantic even in C++23 mode.
if cpp.get_id() == 'clang'
    catch2_dep = declare_dependency(
        dependencies : catch2_dep,
        compile_args : cpp.get_supported_arguments('-Wno-c2y-extensions'),
    )
endif

test_bus = executable('test-bus',
    'unit/test_bus.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('bus', test_bus)

test_cpu = executable('test-cpu',
    'unit/test_cpu.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('cpu', test_cpu)

test_ppu = executable('test-ppu',
    'unit/test_ppu.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('ppu', test_ppu)

test_nrom = executable('test-nrom',
    'unit/test_nrom.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('nrom', test_nrom)

test_region = executable('test-region',
    'unit/test_region.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('region', test_region)

if get_option('enable_cli')
    cli_python = import('python').find_installation()
    test('cli-region', cli_python,
        args : [files('integration/test_cli_region.py'), mapperbus_cli],
        depends : mapperbus_cli,
    )
    test('cli-flash', cli_python,
        args : [files('integration/test_cli_flash.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-jy', cli_python,
        args : [files('integration/test_cli_jy.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-sachen-txc', cli_python,
        args : [files('integration/test_cli_sachen_txc.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-sachen512', cli_python,
        args : [files('integration/test_cli_sachen512.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-sachen513', cli_python,
        args : [files('integration/test_cli_sachen513.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-sachen262', cli_python,
        args : [files('integration/test_cli_sachen262.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-kof97', cli_python,
        args : [files('integration/test_cli_kof97.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-nitra250', cli_python,
        args : [files('integration/test_cli_nitra250.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-kasheng115', cli_python,
        args : [files('integration/test_cli_kasheng115.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-scrambled114', cli_python,
        args : [files('integration/test_cli_scrambled114.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-h2288', cli_python,
        args : [files('integration/test_cli_h2288.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-t9552', cli_python,
        args : [files('integration/test_cli_t9552.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-waixing-mixed-chr', cli_python,
        args : [files('integration/test_cli_waixing_mixed_chr.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-fs303', cli_python,
        args : [files('integration/test_cli_fs303.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mrcm196', cli_python,
        args : [files('integration/test_cli_mrcm196.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper197', cli_python,
        args : [files('integration/test_cli_mapper197.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper198', cli_python,
        args : [files('integration/test_cli_mapper198.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-fs309', cli_python,
        args : [files('integration/test_cli_fs309.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper202', cli_python,
        args : [files('integration/test_cli_mapper202.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper205', cli_python,
        args : [files('integration/test_cli_mapper205.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper208', cli_python,
        args : [files('integration/test_cli_mapper208.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper215', cli_python,
        args : [files('integration/test_cli_mapper215.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper218', cli_python,
        args : [files('integration/test_cli_mapper218.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper219', cli_python,
        args : [files('integration/test_cli_mapper219.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper221', cli_python,
        args : [files('integration/test_cli_mapper221.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper227', cli_python,
        args : [files('integration/test_cli_mapper227.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper228', cli_python,
        args : [files('integration/test_cli_mapper228.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper230', cli_python,
        args : [files('integration/test_cli_mapper230.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper233', cli_python,
        args : [files('integration/test_cli_mapper233.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper234', cli_python,
        args : [files('integration/test_cli_mapper234.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper235', cli_python,
        args : [files('integration/test_cli_mapper235.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper236', cli_python,
        args : [files('integration/test_cli_mapper236.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper237', cli_python,
        args : [files('integration/test_cli_mapper237.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper238', cli_python,
        args : [files('integration/test_cli_mapper238.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper241', cli_python,
        args : [files('integration/test_cli_mapper241.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper242', cli_python,
        args : [files('integration/test_cli_mapper242.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper244', cli_python,
        args : [files('integration/test_cli_mapper244.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper245', cli_python,
        args : [files('integration/test_cli_mapper245.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper246', cli_python,
        args : [files('integration/test_cli_mapper246.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper252', cli_python,
        args : [files('integration/test_cli_mapper252.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper253', cli_python,
        args : [files('integration/test_cli_mapper253.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper254', cli_python,
        args : [files('integration/test_cli_mapper254.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-mapper255', cli_python,
        args : [files('integration/test_cli_mapper255.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-datach', cli_python,
        args : [files('integration/test_cli_datach.py'), mapperbus_cli],
        depends : mapperbus_cli,
        timeout : 60,
    )
    test('cli-dcs', cli_python,
        args : [files('integration/test_cli_dcs.py'), mapperbus_cli],
        depends : mapperbus_cli,
    )
endif

test_rom_database = executable('test-rom-database',
    'unit/test_rom_database.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('rom-database', test_rom_database)

test_apu = executable('test-apu',
    'unit/test_apu.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('apu', test_apu)

test_mappers = executable('test-mappers',
    'unit/test_mappers.cpp',
    'unit/test_mapper_boards.cpp',
    'unit/test_irem.cpp',
    'unit/test_sunsoft_boards.cpp',
    'unit/test_dcs.cpp',
    'unit/test_taito.cpp',
    'unit/test_taito_x1005.cpp',
    'unit/test_taito_x1017.cpp',
    'unit/test_jaleco_ss88006.cpp',
    'unit/test_jaleco_discrete.cpp',
    'unit/test_irem_lrog017.cpp',
    'unit/test_namco175340.cpp',
    'unit/test_mmc3_variants.cpp',
    'unit/test_rambo1.cpp',
    'unit/test_bandai_fcg.cpp',
    'unit/test_datach.cpp',
    'unit/test_sachen_txc.cpp',
    'unit/test_sachen512.cpp',
    'unit/test_sachen513.cpp',
    'unit/test_sachen262.cpp',
    'unit/test_kof97.cpp',
    'unit/test_nitra250.cpp',
    'unit/test_kasheng115.cpp',
    'unit/test_scrambled114.cpp',
    'unit/test_h2288.cpp',
    'unit/test_t9552.cpp',
    'unit/test_waixing_mixed_chr.cpp',
    'unit/test_fs303.cpp',
    'unit/test_mrcm196.cpp',
    'unit/test_mapper197.cpp',
    'unit/test_mapper198.cpp',
    'unit/test_fs309.cpp',
    'unit/test_mapper202.cpp',
    'unit/test_mapper205.cpp',
    'unit/test_mapper208.cpp',
    'unit/test_mapper215.cpp',
    'unit/test_mapper218.cpp',
    'unit/test_mapper219.cpp',
    'unit/test_mapper221.cpp',
    'unit/test_mapper227.cpp',
    'unit/test_mapper228.cpp',
    'unit/test_mapper230.cpp',
    'unit/test_mapper233.cpp',
    'unit/test_mapper234.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
# Full-chip snapshot validation is more expensive without optimization or under ASan/UBSan.
mapper_test_sanitize = get_option('b_sanitize')
mapper_test_timeout = 60
if mapper_test_sanitize.contains('address') or mapper_test_sanitize.contains('undefined')
    # The exhaustive matrices execute millions of instrumented reads and
    # snapshots. Keep a finite budget separate from ordinary debug builds.
    mapper_test_timeout = 600
elif get_option('optimization') == '0'
    mapper_test_timeout = 120
endif
# Keep the older multicart matrices separate from unrelated mapper families.
test('mappers', test_mappers,
    args : ['~[mapper227]~[mapper228]~[mapper230]~[mapper233]~[mapper234]'],
    timeout : mapper_test_timeout,
)
test('mapper-multicarts', test_mappers,
    args : ['[mapper227],[mapper228],[mapper230],[mapper233],[mapper234]'],
    timeout : mapper_test_timeout,
)

# J.Y. Company is a substantial family; isolate it without dropping any cases.
test_jy_company = executable('test-jy-company',
    'unit/test_jy_company.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('jy-company', test_jy_company, timeout : mapper_test_timeout)

# Flash programming/replay is substantial under sanitizers; retain all cases separately.
test_flash_boards = executable('test-flash-boards',
    'unit/test_flash_boards.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('flash-boards', test_flash_boards, timeout : mapper_test_timeout)

# Keep large per-board matrices outside the shared mapper timeout budget.
test_mapper235 = executable('test-mapper235',
    'unit/test_mapper235.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper235', test_mapper235, timeout : mapper_test_timeout)

test_mapper236 = executable('test-mapper236',
    'unit/test_mapper236.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper236', test_mapper236, timeout : mapper_test_timeout)

test_mapper237 = executable('test-mapper237',
    'unit/test_mapper237.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper237', test_mapper237, timeout : mapper_test_timeout)

test_mapper238 = executable('test-mapper238',
    'unit/test_mapper238.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper238', test_mapper238, timeout : mapper_test_timeout)

test_mapper241 = executable('test-mapper241',
    'unit/test_mapper241.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper241', test_mapper241, timeout : mapper_test_timeout)

test_mapper242 = executable('test-mapper242',
    'unit/test_mapper242.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper242', test_mapper242, timeout : mapper_test_timeout)

test_mapper244 = executable('test-mapper244',
    'unit/test_mapper244.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper244', test_mapper244, timeout : mapper_test_timeout)

test_mapper245 = executable('test-mapper245',
    'unit/test_mapper245.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper245', test_mapper245, timeout : mapper_test_timeout)

test_mapper246 = executable('test-mapper246',
    'unit/test_mapper246.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper246', test_mapper246, timeout : mapper_test_timeout)

test_mapper252 = executable('test-mapper252',
    'unit/test_mapper252.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper252', test_mapper252, timeout : mapper_test_timeout)

test_mapper253 = executable('test-mapper253',
    'unit/test_mapper253.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper253', test_mapper253, timeout : mapper_test_timeout)

test_mapper254 = executable('test-mapper254',
    'unit/test_mapper254.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper254', test_mapper254, timeout : mapper_test_timeout)

foreach mapper_id : [
    '006',
    '027',
    '042',
    '043',
    '044',
    '045',
    '047',
    '050',
    '052',
    '055',
    '059',
    '060',
    '063',
    '083',
    '096',
    '105',
    '108',
    '112',
    '120',
    '122',
    '134',
    '142',
    '164',
    '166',
    '174',
    '183',
    '189',
    '190',
    '191',
    '261',
    '274',
    '283',
    '012',
    '014',
    '015',
    '017',
    '029',
    '037',
    '040',
    '041',
    '049',
    '056',
    '057',
    '086',
    '091',
    '103',
    '104',
    '106',
    '116',
    '117',
    '121',
    '124',
    '125',
    '126',
    '128',
    '155',
    '144',
    '156',
    '160',
    '162',
    '163',
    '165',
    '168',
    '176',
    '177',
    '185',
    '187',
    '188',
    '224',
    '257',
    '260',
    '266',
    '267',
    '268',
    '269',
    '271',
    '272',
    '273',
    '099',
    '222',
    '270',
    '284',
    '285',
    '286',
    '287',
    '288',
    '289',
    '290',
    '291',
    '292',
    '293',
    '294',
    '297',
    '298',
    '299',
    '300',
    '301',
    '302',
    '304',
    '305',
    '306',
    '307',
    '308',
    '309',
    '310',
    '312',
    '313',
    '314',
    '315',
    '319',
    '320',
    '321',
    '322',
    '323',
    '324',
    '325',
    '326',
    '327',
    '328',
    '330',
    '331',
    '332',
    '333',
    '334',
    '335',
    '336',
    '337',
    '338',
    '339',
    '340',
    '341',
    '342',
    '344',
    '345',
    '346',
    '347',
    '348',
    '349',
    '350',
    '353',
    '354',
    '355',
    '356',
    '357',
    '359',
    '360',
    '361',
    '362',
    '364',
    '365',
    '366',
    '367',
    '368',
    '369',
    '370',
    '371',
    '372',
    '373',
    '374',
    '375',
    '376',
    '377',
    '378',
    '379',
    '380',
    '381',
    '382',
    '383',
    '384',
    '385',
    '389',
    '391',
    '392',
    '393',
    '394',
    '395',
    '396',
    '398',
    '399',
    '400',
    '401',
    '402',
    '403',
    '404',
    '405',
    '406',
    '407',
    '408',
    '409',
    '410',
    '411',
    '412',
    '414',
    '415',
    '416',
    '417',
    '419',
    '422',
    '423',
    '424',
    '425',
    '426',
    '427',
    '429',
    '430',
    '431',
    '433',
    '434',
    '435',
    '436',
    '437',
    '438',
    '439',
    '441',
    '443',
    '444',
    '445',
    '446',
    '447',
    '448',
    '449',
    '450',
    '451',
    '452',
    '453',
    '454',
    '455',
    '456',
    '458',
    '460',
    '461',
    '463',
    '467',
    '468',
    '470',
    '471',
    '472',
    '473',
    '474',
    '481',
    '487',
    '493',
    '495',
    '497',
    '514',
    '515',
    '516',
    '517',
    '518',
    '519',
    '520',
    '521',
    '522',
    '523',
    '524',
    '525',
    '526',
    '527',
    '528',
    '529',
    '530',
    '533',
    '548',
]
    test_mapper = executable('test-mapper' + mapper_id,
        'unit/test_mapper' + mapper_id + '.cpp',
        dependencies : [mapperbus_core_dep, catch2_dep],
    )
    # These boards exhaustively exercise their decoded address aliases.
    timeout = mapper_id in ['403', '405', '407', '497'] ? mapper_test_timeout * 2 : mapper_test_timeout
    test('mapper' + mapper_id, test_mapper, timeout : timeout)
endforeach

test('fs305', executable('test-fs305',
    'unit/test_fs305.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
), timeout : mapper_test_timeout)

test('middle_boards', executable('test-middle_boards',
    'unit/test_middle_boards.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
), timeout : mapper_test_timeout)

test('ball-supervision', executable('test-ball-supervision',
    'unit/test_ball_supervision.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
), timeout : mapper_test_timeout)

test_mapper296 = executable('test-mapper296',
    'unit/test_vt3x.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper296', test_mapper296, timeout : mapper_test_timeout)

# The exhaustive MMC3 alias matrix exceeds the ordinary mapper budget.
test_mapper351 = executable('test-mapper351',
    'unit/test_mapper351.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper351', test_mapper351, timeout : mapper_test_timeout * 3)

# The exhaustive PRG and CHR banking matrices exceed the ordinary mapper budget.
test_mapper432 = executable('test-mapper432',
    'unit/test_mapper432.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper432', test_mapper432, timeout : mapper_test_timeout * 2)

# The exhaustive outer-register address matrix needs headroom under parallel load.
test_mapper457 = executable('test-mapper457',
    'unit/test_mapper457.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper457', test_mapper457, timeout : mapper_test_timeout * 2)

test_one_bus = executable('test-one-bus',
    'unit/test_one_bus.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('one-bus', test_one_bus, timeout : mapper_test_timeout)

test_battle_city_render = executable('test-battle-city-render',
    'integration/test_battle_city_render.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('battle-city-render', test_battle_city_render, workdir : meson.project_source_root())

test_ring_buffer = executable('test-ring-buffer',
    'unit/test_ring_buffer.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('ring-buffer', test_ring_buffer)

test_save_state = executable('test-save-state',
    'unit/test_save_state.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('save-state', test_save_state)

test_battery_save = executable('test-battery-save',
    'unit/test_battery_save.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('battery-save', test_battery_save)

test_fds = executable('test-fds',
    'unit/test_fds.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('fds', test_fds)

test_fds_system = executable('test-fds-system',
    'unit/test_fds_system.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('fds-system', test_fds_system)

test_mmc5 = executable('test-mmc5',
    'unit/test_mmc5.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mmc5', test_mmc5, timeout : mapper_test_timeout)

test_mmc5_vrc7 = executable('test-mmc5-vrc7',
    'unit/test_mmc5_vrc7.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mmc5-vrc7', test_mmc5_vrc7)

test_audio_pipeline = executable('test-audio-pipeline',
    'unit/test_audio_pipeline.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('audio-pipeline', test_audio_pipeline)

test_emulation_session = executable('test-emulation-session',
    'unit/test_emulation_session.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('emulation-session', test_emulation_session, workdir : meson.project_source_root())
test_live_microphone = executable('test-live-microphone',
    'unit/test_live_microphone.cpp', dependencies : [mapperbus_app_dep, catch2_dep])
test('live-microphone', test_live_microphone)

test_configuration = executable('test-configuration',
    'unit/test_configuration.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('configuration', test_configuration)

test_rom_source = executable('test-rom-source',
    'unit/test_rom_source.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
# Run the new mapper's full loading matrix within its own unchanged timeout budget.
test('rom-source', test_rom_source, args : ['~[mapper237]~[mapper238]~[mapper241]~[mapper242]~[mapper244]~[mapper245]~[mapper246]~[mapper252]~[mapper253]~[mapper254]~[mapper230]~[mapper233]~[mapper234]~[mapper235]~[mapper236]'])
test('rom-source-mapper237', test_rom_source, args : ['[mapper237]'])
test('rom-source-mapper238', test_rom_source, args : ['[mapper238]'])
test('rom-source-mapper241', test_rom_source, args : ['[mapper241]'])
test('rom-source-mapper242', test_rom_source, args : ['[mapper242]'])
test('rom-source-mapper244', test_rom_source, args : ['[mapper244]'])
test('rom-source-mapper245', test_rom_source, args : ['[mapper245]'])
test('rom-source-mapper246', test_rom_source, args : ['[mapper246]'])
test('rom-source-mapper252', test_rom_source, args : ['[mapper252]'])
test('rom-source-mapper253', test_rom_source, args : ['[mapper253]'])
test('rom-source-mapper254', test_rom_source, args : ['[mapper254]'])
test('rom-source-multicarts', test_rom_source,
    args : ['[mapper230],[mapper233],[mapper234],[mapper235],[mapper236]'],
)

test_state_storage = executable('test-state-storage',
    'unit/test_state_storage.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('state-storage', test_state_storage)

test_xbrz = executable('test-xbrz',
    'unit/test_xbrz.cpp',
    dependencies : [mapperbus_upscalers_dep, catch2_dep],
)
test('xbrz', test_xbrz)

if get_option('enable_nodalkit_gui')
    gui_test_dep = nodalkit_dep
    if host_machine.system() == 'linux'
        gui_test_dep = declare_dependency(
            dependencies : [nodalkit_dep, dependency('fontconfig')],
            sources : files('support/fontconfig_cleanup.cpp'),
        )
    endif

    # Compile the production controller without host audio/gamepad adapters.
    # GuiHost supplies a software window/event loop and controlled file pickers.
    test_gui_bios = executable('test-gui-bios',
        'integration/test_gui_bios.cpp',
        mapperbus_gui_controller_sources,
        dependencies : [mapperbus_app_dep, gui_test_dep, mapperbus_upscalers_dep, catch2_dep],
        cpp_args : ['-DMAPPERBUS_VERSION="' + meson.project_version() + '"'],
    )
    test('gui-bios', test_gui_bios, timeout : 60)

    test_gui_rom_recovery = executable('test-gui-rom-recovery',
        'integration/test_gui_rom_recovery.cpp',
        dependencies : [mapperbus_app_dep, gui_test_dep, catch2_dep],
    )
    test('gui-rom-recovery', test_gui_rom_recovery)

    test_gui_close = executable('test-gui-close',
        'integration/test_gui_close.cpp',
        dependencies : [mapperbus_app_dep, gui_test_dep, catch2_dep],
    )
    test('gui-close', test_gui_close)

    test_input_binding_table = executable('test-input-binding-table',
        'unit/test_input_binding_table.cpp',
        include_directories : mapperbus_inc,
        dependencies : [gui_test_dep, catch2_dep],
    )
    test('input-binding-table', test_input_binding_table)

    if sdl3_dep.found()
        test_nodalkit_input = executable('test-nodalkit-input',
            'unit/test_nodalkit_input.cpp',
            dependencies : [mapperbus_app_dep, gui_test_dep, sdl3_dep, catch2_dep],
            cpp_args : ['-DMAPPERBUS_HAVE_SDL3_GAMEPAD'],
        )
        test('nodalkit-input', test_nodalkit_input)
    endif
endif

test_cpu_accuracy = executable('test-cpu-accuracy',
    'unit/test_cpu_accuracy.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('cpu-accuracy', test_cpu_accuracy, workdir : meson.project_source_root())

# Public hardware diagnostics are opt-in and hash-checked at runtime.
test_dma_diagnostics = executable('test-dma-diagnostics',
    'integration/test_dma_diagnostics.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('dma-diagnostics', test_dma_diagnostics,
    args : ['--allow-running-no-tests'], timeout : 120)

test_interrupt_diagnostics = executable('test-interrupt-diagnostics',
    'integration/test_interrupt_diagnostics.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('interrupt-diagnostics', test_interrupt_diagnostics,
    args : ['--allow-running-no-tests'], timeout : 120)

test_ppu_diagnostics = executable('test-ppu-diagnostics',
    'integration/test_ppu_diagnostics.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('ppu-diagnostics', test_ppu_diagnostics,
    args : ['--allow-running-no-tests'], timeout : 240)

test_mapper_timing = executable('test-mapper-timing',
    'unit/test_mapper_timing.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('mapper-timing', test_mapper_timing)

if get_option('enable_sdl3')
    # Manual timing experiment, excluded from normal builds and test runs.
    executable('probe-input-lag',
        '../tools/probe_input_lag.cpp',
        dependencies : [mapperbus_app_dep, mapperbus_sdl3_dep],
        build_by_default : false,
    )

    test_fsr1 = executable('test-fsr1',
        'unit/test_fsr1.cpp',
        dependencies : [mapperbus_sdl3_dep, catch2_dep],
    )
    test('fsr1', test_fsr1)

    test_sdl3_audio = executable('test-sdl3-audio',
        'unit/test_sdl3_audio.cpp', dependencies : [mapperbus_sdl3_audio_dep, mapperbus_app_dep, catch2_dep])
    test('sdl3-audio', test_sdl3_audio, env : ['SDL_AUDIODRIVER=dummy'])

    test_sdl3_microphone = executable('test-sdl3-microphone',
        'unit/test_sdl3_microphone.cpp', dependencies : [mapperbus_sdl3_dep, mapperbus_app_dep, catch2_dep])
    test('sdl3-microphone', test_sdl3_microphone, env : ['SDL_AUDIODRIVER=dummy'])
    test_sdl3_input = executable('test-sdl3-input',
        'unit/test_sdl3_input.cpp',
        dependencies : [mapperbus_sdl3_dep, mapperbus_app_dep, catch2_dep],
    )
    test('sdl3-input', test_sdl3_input)

    test_sdl3_gpu = executable('test-sdl3-gpu',
        'integration/test_sdl3_gpu.cpp',
        dependencies : [mapperbus_sdl3_dep, catch2_dep],
    )
    test('sdl3-gpu', test_sdl3_gpu)
endif

# Licensed BIOS/game assets are opt-in; ordinary CI reports these cases skipped.
test_controller_compatibility = executable('test-controller-compatibility',
    'integration/test_controller_compatibility.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('controller-compatibility', test_controller_compatibility,
    args : ['--allow-running-no-tests'], timeout : 240)

test_fds_compatibility = executable('test-fds-compatibility',
    'integration/test_fds_compatibility.cpp',
    dependencies : [mapperbus_app_dep, catch2_dep],
)
test('fds-compatibility', test_fds_compatibility,
    args : ['--allow-running-no-tests'], timeout : 720)

test_fds_diagnostics = executable('test-fds-diagnostics',
    'integration/test_fds_diagnostics.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
)
test('fds-diagnostics', test_fds_diagnostics,
    args : ['--allow-running-no-tests'], timeout : 300)

# Original read-only capture ROM; generated without a BIOS or external assembler.
probe_python = import('python').find_installation()
fds_audio_probe = custom_target('fds-audio-probe',
    input : '../tools/build_fds_audio_probe.py',
    output : ['fds-audio-probe.fds', 'fds-audio-probe.json'],
    command : [probe_python, '@INPUT@', '--output', '@OUTPUT0@', '--manifest', '@OUTPUT1@'],
)
test_fds_audio_probe = executable('test-fds-audio-probe',
    'integration/test_fds_audio_probe.cpp',
    dependencies : [mapperbus_core_dep, catch2_dep],
    cpp_args : ['-DMAPPERBUS_FDS_AUDIO_PROBE_PATH="' + (meson.current_build_dir() / 'fds-audio-probe.fds') + '"'],
)
test('fds-audio-probe', test_fds_audio_probe, depends : fds_audio_probe, timeout : 120)
