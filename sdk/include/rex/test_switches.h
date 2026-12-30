// The settings that exist for tests only: checks of a fast path against the slow one, censuses, traces, A/B runs.
// With REX_NO_TEST_SWITCHES (a release build: -DMIDWAY_RELEASE=ON) each of these reads as the value written here, which
// is its default, at compile time, and its definition is gone. Without it this list does nothing.
// input_script, input_live_file and the picture captures stay in a release: the file that ships is the one the runs test.
#pragma once

#ifdef REX_NO_TEST_SWITCHES
#define REX_TEST_SWITCH_banjo_cpu_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_deko3d_command_stage_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_deko3d_push_constants_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_deko3d_txq_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_hot_merged_loads_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_ab_s ~, int32_t(4), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_ab_target ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_ab_targets ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_chain_reuse_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_blend_skip_exclude ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_build_delay_ms ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_draw_kinds ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_draw_log_every ~, int32_t(6), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_draw_log_s ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_draw_log_until_s ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_edram_carry_always ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_fast_census ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_fast_force ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_gpu_shaders ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_no_stream_convert ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_null_ps ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_packet_census ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_poison_slots ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_push_lines ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_repeat_census ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_replay_state ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_resolve_trace ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_rtt_static ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_shadow_census ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_show_cycle_s ~, int32_t(20), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_show_gamma ~, 1.0, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_show_texture ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_skip_shaders ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_smaa_compare_s ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_stream_dump_vs ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_terrain ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_tile_twins ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_trim_poison ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_diag_unleashed_census ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_fast_draw_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_fetch_cache_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_persistent_shared_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_record_extents_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_replay_group_pointers_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_resource_objects_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_set_words_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_shadow_sort_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_snapshot_deltas_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_store_cards_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_texture_slot_skip_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_renut_whole_buffers_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_xma_frame_cache_chain_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_banjo_xma_frame_cache_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_blur_renut_host_batch_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_heap_used_bitmap_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_masseffect_io_preload_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_menu_diag_keys ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_menu_diag_open_at_s ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_midway_diag_lists ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_diag_particles ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_diag_passes_s ~, int32_t(0), REX_TS_DROP
#define REX_TEST_SWITCH_midway_diag_scripts ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_renut_stream_resolves_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_tangent_memo_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_time_lists ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_midway_unit_times ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_pgr3_renut_page_hashes_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_renut_diag_bench_cycle ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_renut_diag_bench_cycle_reports ~, int32_t(4), REX_TS_DROP
#define REX_TEST_SWITCH_renut_diag_ps_constants ~, std::string(""), REX_TS_DROP
#define REX_TEST_SWITCH_renut_fetch_upload_memo_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_renut_xmo_pcm_store_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_sasrt_gpu_smaa_quad_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_sasrt_renut_texture_memo_fetch_only_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_ssasr_gpu_sun_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_ssasr_renut_host50_verify ~, false, REX_TS_DROP
#define REX_TEST_SWITCH_stfs_read_verify ~, false, REX_TS_DROP
#endif
