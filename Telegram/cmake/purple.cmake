# Purple Telegram's part of the Telegram target: its sources, the purple-core
# submodule, and the branding. Telegram/CMakeLists.txt pulls this file in with
# one line, so an upstream merge meets that line instead of these lists. New
# Purple sources go here, never into CMakeLists.txt. See
# docs/purple/upstream_hooks.md.
#
# The include has to sit right after the build_macstore endif, because:
# - the branding below overrides bundle_identifier and output_name, which
#   CMakeLists.txt reads next (bundle_identifier_plist, the target properties,
#   Telegram.plist and the output folder test);
# - the -I order stays SourceFiles, then purple-core, because the call below
#   names both. CMakeLists.txt adds SourceFiles again further down, and CMake
#   drops that duplicate;
# - set_source_files_properties is scoped to a directory, and include() stays
#   in Telegram/, so the toml++ property still reaches the purple-core sources.
# The Purple objects are linked after upstream's, not among them.

# The Work Mode core (parser, splicer, state, engine) lives in the purple-core
# submodule so the Android app can compile the very same sources - see
# docs/purple/config.md. Only the platform layer around it is in SourceFiles.
get_filename_component(purple_core_loc ThirdParty/purple_core REALPATH)

if (NOT build_macstore)
    if (CMAKE_GENERATOR STREQUAL Xcode)
        set(bundle_identifier "com.tdesktop.PurpleTelegram$<$<CONFIG:Debug>:Debug>")
    else()
        set(bundle_identifier "com.tdesktop.PurpleTelegram")
    endif()
    set(output_name "Purple Telegram")
endif()

nice_target_sources(Telegram ${src_loc}
PRIVATE
    purple/purple_quit_defaults.cpp
    purple/purple_quit_defaults.h
    purple/purple_control.cpp
    purple/purple_control.h
    purple/purple_control_commands.cpp
    purple/purple_control_commands.h
    purple/purple_control_media.h
    purple/purple_control_media.cpp
    purple/purple_control_media_app.cpp
    purple/purple_music_bookmark.h
    purple/purple_chat_palette.cpp
    purple/purple_chat_palette.h
    purple/purple_chat_palette_search.h
    purple/purple_exact_search.h
    purple/purple_control_endpoint.cpp
    purple/purple_control_endpoint.h
    purple/purple_control_protocol.cpp
    purple/purple_control_protocol.h
    purple/purple_control_server.cpp
    purple/purple_control_subscriptions.h
    purple/purple_control_subscriptions.cpp
    purple/purple_control_server.h
    purple/purple_control_settings.cpp
    purple/purple_control_posts.cpp
    purple/purple_control_posts.h
    purple/purple_control_posts_app.cpp
    purple/purple_control_posts_ui.cpp
    purple/purple_control_posts_ui.h
    purple/purple_control_send.cpp
    purple/purple_control_send.h
    purple/purple_control_send_app.cpp
    purple/purple_control_send_text.cpp
    purple/purple_control_send_text.h
    purple/purple_archive_sqlite.cpp
    purple/purple_archive_sqlite.h
    purple/purple_archive_v2_schema.cpp
    purple/purple_archive_v2_schema.h
    purple/purple_archive_v2_storage.cpp
    purple/purple_archive_v2_store.cpp
    purple/purple_archive_v2_store.h
    purple/purple_archive_v2_writer.cpp
    purple/purple_archive_v2_writer.h
    purple/purple_archive_v2_service.cpp
    purple/purple_archive_v2_service.h
    purple/purple_archive_v2_acquisition.cpp
    purple/purple_archive_v2_acquisition.h
    purple/purple_archive_v2_download.cpp
    purple/purple_archive_previous.cpp
    purple/purple_archive_previous.h
    purple/purple_archive_v2_quota.cpp
    purple/purple_archive_v2_views.cpp
    purple/purple_archive_v2_ui.cpp
    purple/purple_archive_v2_boxes.cpp
    purple/purple_archive_v2_boxes.h
    purple/purple_archive_menu.cpp
    purple/purple_archive_menu.h
    purple/purple_archive_crypto.cpp
    purple/purple_archive_crypto.h
    purple/purple_archive_capture.cpp
    purple/purple_archive_capture.h
    purple/purple_archive_lifecycle_capture.cpp
    purple/purple_archive_lifecycle_capture.h
    purple/purple_archive_files.cpp
    purple/purple_archive_files.h
    purple/purple_account_config.cpp
    purple/purple_account_appwide_removal.h
    purple/purple_account_config.h
    purple/purple_account_send_queue.h
    purple/purple_media_reply_settings.cpp
    purple/purple_media_reply_settings.h
    purple/purple_media_reply_presentation.h
    purple/purple_media_reply_adapter.cpp
    purple/purple_media_reply_adapter.h
    purple/purple_app_services.cpp
    purple/purple_app_services.h
    purple/purple_call_lock.cpp
    purple/purple_call_lock.h
    purple/purple_build_checks.cpp
    purple/purple_bypass.h
    purple/purple_chat_menus.cpp
    purple/purple_chat_menus.h
    purple/purple_markdown_delivery.cpp
    purple/purple_markdown_delivery.h
    purple/purple_markdown_current.cpp
    purple/purple_markdown_current.h
    purple/purple_markdown_source.cpp
    purple/purple_markdown_source.h
    purple/purple_clipboard_html.cpp
    purple/purple_clipboard_html.h
    purple/purple_copy.cpp
    purple/purple_copy.h
    purple/purple_copy_messages.cpp
    purple/purple_article_markdown.cpp
    purple/purple_article_markdown.h
    purple/purple_call_collage_layout.cpp
    purple/purple_call_collage_layout.h
    purple/purple_call_snapshot.cpp
    purple/purple_call_snapshot.h
    purple/purple_call_snapshot_input.h
    purple/purple_call_snapshot_name.h
    purple/purple_call_snapshot_render.cpp
    purple/purple_call_snapshot_render.h
    purple/purple_config.cpp
    purple/purple_config.h
    purple/purple_settings_editor.cpp
    purple/purple_settings_editor.h
    purple/purple_settings_draft.h
    purple/purple_settings_focus.h
    purple/purple_settings_confirm_gesture.h
    purple/purple_settings_review_display.h
    purple/purple_settings_structures.cpp
    purple/purple_settings_structures.h
    purple/purple_settings_collection_ui.cpp
    purple/purple_settings_collection_ui.h
    purple/purple_settings_tree.cpp
    purple/purple_settings_tree.h
    purple/purple_settings_customize.cpp
    purple/purple_settings_customize.h
    purple/purple_settings_customize_look.h
    purple/purple_config_file.cpp
    purple/purple_config_file.h
    purple/purple_device.cpp
    purple/purple_device.h
    purple/purple_emoji_render.h
    purple/purple_emoji_render.cpp
    purple/purple_emoji_large.h
    purple/purple_emoji_large.cpp
    purple/purple_emoji_large_store.h
    purple/purple_emoji_large_store.cpp
    purple/purple_emoji_large_render.h
    purple/purple_emoji_large_setting.cpp
    purple/purple_emoji_large_setting.h
    purple/purple_emoji_large_render.cpp
    purple/purple_emoji_export.cpp
    purple/purple_emoji_export.h
    purple/purple_emoji_export_queue.cpp
    purple/purple_emoji_export_queue.h
    purple/purple_emoji_export_worker.cpp
    purple/purple_emoji_export_worker.h
    purple/purple_emoji_export_store.cpp
    purple/purple_emoji_export_store.h
    purple/purple_emoji_export_path.h
    purple/purple_webp_paste.cpp
    purple/purple_webp_paste.h
    purple/purple_webp_paste_mac.h
    purple/purple_webp_paste_route.cpp
    purple/purple_webp_paste_route.h
    purple/purple_focus.cpp
    purple/purple_focus.h
    purple/purple_forward_copies.cpp
    purple/purple_forward_copies.h
    purple/purple_forward_copy_plan.h
    purple/purple_folder_strip.cpp
    purple/purple_folder_strip.h
    purple/purple_view_ids.h
    purple/purple_window_session_controller.h
    purple/purple_work_view.cpp
    purple/purple_work_view.h
    purple/purple_gate.cpp
    purple/purple_gate.h
    purple/purple_history.cpp
    purple/purple_chat_background.cpp
    purple/purple_chat_background.h
    purple/purple_keys.cpp
    purple/purple_keys.h
    purple/purple_key_repeat.h
    purple/purple_kill_backward.h
    purple/purple_key_scroll.h
    purple/purple_keys_colors.h
    purple/purple_keys_mx.h
    purple/purple_keys_ui.cpp
    purple/purple_keys_ui.h
    purple/purple_status_bar.h
    purple/purple_keys_unread.h
    purple/purple_keys_work_mode.h
    purple/purple_list_filter_keys.h
    purple/purple_list_selection.h
    purple/purple_keys_zen.h
    purple/purple_notice_state.h
    purple/purple_diagnostics.cpp
    purple/purple_diagnostics.h
    purple/purple_diagnostics_ui.cpp
    purple/purple_diagnostics_ui.h
    purple/purple_notices.cpp
    purple/purple_notices.h
    purple/purple_passcode_cover.cpp
    purple/purple_passcode_cover.h
    purple/purple_privacy_screen.cpp
    purple/purple_privacy_screen.h
    purple/purple_privacy_canvas.cpp
    purple/purple_privacy_canvas.h
    purple/purple_privacy_state.h
    purple/purple_privacy_weather.h
    purple/purple_privacy_weather_location.h
    purple/purple_privacy_weather_proxy.h
    purple/purple_privacy_clocks.h
    purple/purple_message_hint_placement.h
    purple/purple_hint_capture.cpp
    purple/purple_hint_capture.h
    purple/purple_hint_labels.h
    purple/purple_hint_hydra.cpp
    purple/purple_hint_hydra.h
    purple/purple_hint_item_identity.h
    purple/purple_hint_mnemonics.h
    purple/purple_hint_role.h
    purple/purple_hint_paint.cpp
    purple/purple_hint_paint.h
    purple/purple_hint_targets.cpp
    purple/purple_hint_targets.h
    purple/purple_message_hints.cpp
    purple/purple_message_hints.h
    purple/purple_instant_replaces.cpp
    purple/purple_instant_replaces.h
    purple/purple_last_seen.cpp
    purple/purple_last_seen.h
    purple/purple_last_seen_ui.cpp
    purple/purple_last_seen_ui.h
    purple/purple_list_menu.cpp
    purple/purple_list_menu.h
    purple/purple_download_pick.h
    purple/purple_downloads.cpp
    purple/purple_downloads.h
    purple/hooks/downloads.h
    purple/purple_media_playback.cpp
    purple/purple_media_playback.h
    purple/hooks/music_listening.h
    purple/purple_music_listening_privacy.cpp
    purple/purple_music_listening_settings.cpp
    purple/purple_playlist_streaming_source.cpp
    purple/purple_playlist_streaming_source.h
    purple/purple_playlist_cache_bridge.cpp
    purple/purple_playlist_cache_bridge.h
    purple/purple_playlist_managed_cache.cpp
    purple/purple_playlist_managed_cache.h
    purple/purple_playlist_owned_transfer.cpp
    purple/purple_playlist_owned_transfer.h
    purple/purple_playlist_download_worker.cpp
    purple/purple_playlist_download_state.cpp
    purple/purple_playlist_download_state.h
    purple/purple_playlist_download_files.cpp
    purple/purple_playlist_download_files.h
    purple/purple_playlist_download_job.cpp
    purple/purple_playlist_download_job.h
    purple/purple_playlist_download_registry.cpp
    purple/purple_playlist_download_registry.h
    purple/purple_playlist_download_desktop.cpp
    purple/purple_playlist_download_desktop.h
    purple/purple_playlist_download_box.cpp
    purple/purple_playlist_download_box.h
    purple/purple_playlists_store.cpp
    purple/purple_playlists_store.h
    purple/purple_playlists_worker.cpp
    purple/purple_playlists_worker.h
    purple/purple_playlists_service.cpp
    purple/purple_playlists_service.h
    purple/purple_playlists_box.cpp
    purple/purple_playlists_box.h
    purple/purple_playlists_list.cpp
    purple/purple_playlists_list.h
    purple/purple_playlist_song_list.cpp
    purple/purple_playlist_song_list.h
    purple/purple_playlist_folders.cpp
    purple/purple_playlist_folders.h
    purple/purple_playlists_menu.cpp
    purple/purple_playlists_menu.h
    purple/purple_music_diagnostics.cpp
    purple/purple_music_diagnostics.h
    purple/purple_music_index.cpp
    purple/purple_music_index.h
    purple/purple_music_index_service.cpp
    purple/purple_music_index_service.h
    purple/purple_music_now_playing.cpp
    purple/purple_music_now_playing.h
    purple/purple_music_widgets.cpp
    purple/purple_music_widgets.h
    purple/purple_music_scanner.cpp
    purple/purple_music_scanner.h
    purple/purple_music_section.cpp
    purple/purple_music_section.h
    purple/purple_chat_music.cpp
    purple/purple_chat_music.h
    purple/purple_music_source_roster.cpp
    purple/purple_music_source_roster.h
    purple/purple_playlists_resolve_queue.cpp
    purple/purple_playlists_resolve_queue.h
    purple/purple_playlists_resolver.cpp
    purple/purple_playlists_resolver.h
    purple/purple_playlist_player.cpp
    purple/purple_playlist_player.h
    purple/purple_playlist_player_ui.cpp
    purple/purple_playlist_player_ui.h
    purple/hooks/playlist_player.h
    purple/purple_media_restart.cpp
    purple/purple_media_restart.h
    purple/purple_media_rules.cpp
    purple/purple_media_rules.h
    purple/purple_sleep_timer.cpp
    purple/purple_sleep_timer.h
    purple/purple_sleep_timer_rules.cpp
    purple/purple_sleep_timer_rules.h
    purple/purple_sleep_timer_ui.cpp
    purple/purple_sleep_timer_ui.h
    purple/purple_media_seek.cpp
    purple/purple_media_seek.h
    purple/purple_recording_bin_box.cpp
    purple/purple_recording_bin_box.h
    purple/purple_recording_crypt.cpp
    purple/purple_recording_crypt.h
    purple/purple_recording_mirror.cpp
    purple/purple_recording_mirror.h
    purple/purple_recording_recovery.cpp
    purple/purple_recording_recovery.h
    purple/purple_recording_registry.cpp
    purple/purple_recording_registry.h
    purple/purple_recording_round.cpp
    purple/purple_recording_round.h
    purple/purple_recording_round_media.cpp
    purple/purple_recording_round_media.h
    purple/purple_round_recording.cpp
    purple/purple_round_recording_geometry.h
    purple/hooks/round_recording.h
    purple/purple_recording_dock.cpp
    purple/purple_recording_dock_model.h
    purple/purple_delete_mine.cpp
    purple/purple_delete_mine.h
    purple/purple_delete_mine_plan.h
    purple/purple_delete_mine_ui.cpp
    purple/hooks/recording.h
    purple/purple_recording_settings.cpp
    purple/purple_recording_settings.h
    purple/purple_recording_store.cpp
    purple/purple_recording_store.h
    purple/purple_transcript_book.cpp
    purple/purple_transcript_book.h
    purple/purple_transcripts.cpp
    purple/purple_transcripts.h
    purple/hooks/transcripts.h
    purple/purple_mute.cpp
    purple/purple_mute.h
    purple/purple_notification_privacy.cpp
    purple/purple_notification_privacy.h
    purple/hooks/dialogs_inner_widget.h
    purple/hooks/chat_filters.h
    purple/hooks/history.h
    purple/hooks/media_playback.h
    purple/hooks/media_recording.h
    purple/hooks/media_recording_capture.h
    purple/hooks/music_index.h
    purple/hooks/mute.h
    purple/hooks/work_view.h
    purple/purple_peek.cpp
    purple/purple_peek.h
    purple/purple_peek_controls.cpp
    purple/purple_peek_controls.h
    purple/purple_voice_queue.cpp
    purple/purple_voice_queue.h
    purple/purple_voice_queue_rules.cpp
    purple/purple_voice_queue_rules.h
    purple/purple_wait_gate.cpp
    purple/purple_wait_gate.h
    purple/purple_wait_key_filter.cpp
    purple/purple_wait_key_filter.h
    purple/purple_pinned_music.cpp
    purple/purple_pinned_music.h
    purple/purple_preset_box.cpp
    purple/purple_preset_box.h
    purple/purple_readme.cpp
    purple/purple_readme.h
    purple/purple_row_mark.cpp
    purple/purple_row_mark.h
    purple/purple_schedule.cpp
    purple/purple_schedule.h
    purple/purple_schedule_box.cpp
    purple/purple_schedule_box.h
    purple/purple_seek_rules.cpp
    purple/purple_seek_rules.h
    purple/purple_session_settings.cpp
    purple/purple_session_settings.h
    purple/purple_low_data.cpp
    purple/purple_low_data.h
    purple/purple_low_data_file.cpp
    purple/purple_low_data_file.h
    purple/purple_low_data_files.h
    purple/purple_low_data_flag.h
    purple/purple_low_data_requests.h
    purple/purple_tunnel.cpp
    purple/purple_tunnel.h
    purple/purple_tunnel_flag.h
    purple/purple_tunnel_socket.cpp
    purple/purple_tunnel_socket.h
    purple/purple_proxy_file.cpp
    purple/purple_proxy_file.h
    purple/purple_proxy_file_rules.cpp
    purple/purple_proxy_file_rules.h
    purple/purple_search_pins.cpp
    purple/purple_search_pins.h
    purple/purple_search_pins_rules.h
    purple/purple_suggestions.cpp
    purple/purple_suggestions.h
    purple/purple_birthday_reminders.cpp
    purple/purple_birthday_reminders.h
    purple/purple_picker.cpp
    purple/purple_picker.h
    purple/purple_screentime_box.cpp
    purple/purple_screentime_box.h
    purple/purple_screentime_cover.cpp
    purple/purple_screentime_cover.h
    purple/purple_screentime_history_widget.cpp
    purple/purple_screentime_history_widget.h
    purple/purple_screentime_recorder.cpp
    purple/purple_screentime_recorder.h
    purple/purple_memory_release.cpp
    purple/purple_memory_release.h
    purple/purple_animation_rest.cpp
    purple/purple_animation_rest.h
    purple/purple_painted_once.h
    purple/purple_time_pulse.cpp
    purple/purple_time_pulse.h
    purple/purple_time_pulse_clock.h
    purple/purple_time_pulse_glow.h
    purple/purple_storage_passcode.cpp
    purple/purple_storage_passcode.h
    purple/purple_storage_passcode_wrap.cpp
    purple/purple_settings_chat.h
    purple/purple_settings_section.cpp
    purple/purple_settings_section.h
    purple/purple_sync.cpp
    purple/purple_sync.h
    purple/purple_sync_account_binding.cpp
    purple/purple_sync_account_binding.h
    purple/purple_sync_account_inventory.cpp
    purple/purple_sync_account_inventory.h
    purple/purple_sync_account_recovery.cpp
    purple/purple_sync_account_recovery.h
    purple/purple_sync_account_setup.cpp
    purple/purple_sync_account_setup.h
    purple/purple_sync_candidate_reader.cpp
    purple/purple_sync_candidate_reader.h
    purple/purple_sync_config_apply.cpp
    purple/purple_sync_config_apply.h
    purple/purple_sync_config_history.cpp
    purple/purple_sync_config_history.h
    purple/purple_sync_history_guard.h
    purple/purple_sync_config_post.cpp
    purple/purple_sync_config_post.h
    purple/purple_sync_config_upload.cpp
    purple/purple_sync_config_upload.h
    purple/purple_sync_config_publish.cpp
    purple/purple_sync_config_publish_flow.cpp
    purple/purple_sync_config_publish_flow.h
    purple/purple_sync_config_publish.h
    purple/purple_sync_config_review.cpp
    purple/purple_sync_config_review.h
    purple/purple_sync_config_text.cpp
    purple/purple_sync_config_text.h
    purple/purple_sync_diag.cpp
    purple/purple_sync_diag.h
    purple/purple_sync_magic_box.cpp
    purple/purple_sync_magic_box.h
    purple/purple_sync_magic_chat.cpp
    purple/purple_sync_magic_chat.h
    purple/purple_sync_magic_service.cpp
    purple/purple_sync_magic_service.h
    purple/purple_sync_magic_telegram.cpp
    purple/purple_sync_magic_telegram.h
    purple/purple_sync_retry.h
    purple/purple_sync_request_sender.cpp
    purple/purple_sync_request_sender.h
    purple/purple_sync_chat_service.cpp
    purple/purple_sync_chat_service.h
    purple/purple_sync_chat_write.cpp
    purple/purple_sync_chat_write.h
    purple/purple_sync_chat_io.cpp
    purple/purple_sync_chat_io.h
    purple/purple_sync_chat_scope.h
    purple/purple_sync_chat_requests.cpp
    purple/purple_sync_chat_requests.h
    purple/purple_sync_chat_facts.cpp
    purple/purple_sync_chat_facts.h
    purple/purple_sync_history_scanner.cpp
    purple/purple_sync_history_scanner.h
    purple/purple_sync_auto_store.cpp
    purple/purple_sync_auto_store.h
    purple/purple_sync_auto_transport.cpp
    purple/purple_sync_auto_transport.h
    purple/purple_sync_auto_service.cpp
    purple/purple_sync_auto_service.h
    purple/purple_sync_write_gate.h
    purple/purple_sync_local_store.cpp
    purple/purple_sync_local_store.h
    purple/purple_sync_panel.cpp
    purple/purple_sync_panel.h
    purple/purple_sync_panel_state.h
    purple/purple_sync_review_box.cpp
    purple/purple_sync_review_box.h
    purple/purple_sync_merge.cpp
    purple/purple_sync_merge.h
    purple/purple_sync_setup_box.cpp
    purple/purple_sync_setup_box.h
    purple/purple_system_unlock.h
    purple/purple_translation_exclusions.h
    purple/purple_translation_policy.cpp
    purple/purple_translation_policy.h
    purple/purple_ui_witness.cpp
    purple/purple_ui_witness.h
    purple/purple_user_control.cpp
    purple/purple_user_control.h
    purple/purple_ui_witness_geometry.cpp
    purple/purple_ui_witness_geometry.h
    purple/purple_ui_witness_protocol.cpp
    purple/purple_ui_witness_protocol.h
    purple/purple_user_privacy.cpp
    purple/purple_user_privacy.h
)

nice_target_sources(Telegram ${res_loc} PRIVATE purple/keymaps.qrc)

nice_target_sources(lib_ffmpeg ${src_loc} PRIVATE purple/purple_build_checks.cpp)

if (APPLE)
    nice_target_sources(Telegram ${src_loc} PRIVATE purple/purple_privacy_accessibility_mac.mm)
    nice_target_sources(Telegram ${src_loc} PRIVATE purple/purple_system_unlock_mac.mm)
    target_link_frameworks(Telegram PRIVATE LocalAuthenticationEmbeddedUI)
    nice_target_sources(Telegram ${src_loc} PRIVATE purple/purple_webp_paste_mac.mm)
    nice_target_sources(Telegram ${src_loc} PRIVATE purple/purple_ui_witness_mac.mm purple/purple_archive_backup_mac.mm)
endif()

nice_target_sources(Telegram ${purple_core_loc}
PRIVATE
    purple/purple_archive_envelope.cpp
    purple/purple_archive_envelope.h
    purple/purple_archive_lifecycle.h
    purple/purple_archive_staging.h
    purple/purple_archive_media_lifecycle.h
    purple/purple_archive_views.h
    purple/purple_archive_rows.h
    purple/purple_archive_sql.cpp
    purple/purple_archive_sql.h
    purple/purple_archive_sql_body.cpp
    purple/purple_archive_sql_internal.h
    purple/purple_archive_sql_maintenance.cpp
    purple/purple_archive_sql_maintenance.h
    purple/purple_archive_codec.cpp
    purple/purple_archive_codec.h
    purple/purple_archive_internal.h
    purple/purple_archive_model.cpp
    purple/purple_archive_model.h
    purple/purple_archive_source.cpp
    purple/purple_archive_source.h
    purple/purple_archive_store.cpp
    purple/purple_archive_store.h
    purple/purple_peer_token.cpp
    purple/purple_peer_token.h
    purple/purple_sync_chat.cpp
    purple/purple_sync_chat.h
    purple/purple_sync_chat_magic.cpp
    purple/purple_sync_chat_magic.h
    purple/purple_account_files.cpp
    purple/purple_account_files.h
    purple/purple_local_choice.cpp
    purple/purple_local_choice.h
    purple/purple_config_diff.cpp
    purple/purple_config_diff.h
    purple/purple_config_payload.cpp
    purple/purple_config_payload.h
    purple/purple_config_sync.cpp
    purple/purple_config_sync.h
    purple/purple_engine.cpp
    purple/purple_engine.h
    purple/purple_passcode.cpp
    purple/purple_passcode.h
    purple/purple_media_reply.cpp
    purple/purple_media_reply.h
    purple/purple_media_reply_splice.cpp
    purple/purple_media_reply_splice.h
    purple/purple_playback.cpp
    purple/purple_playback.h
    purple/purple_playlists.cpp
    purple/purple_playlists.h
    purple/purple_playlists_codec.cpp
    purple/purple_playlists_codec.h
    purple/purple_playlists_codec_detail.h
    purple/purple_playlists_cover.cpp
    purple/purple_playlists_cover.h
    purple/purple_playlists_detail.h
    purple/purple_playlists_diff.cpp
    purple/purple_playlists_diff.h
    purple/purple_playlists_inventory.cpp
    purple/purple_playlists_inventory.h
    purple/purple_playlists_local.cpp
    purple/purple_playlists_local.h
    purple/purple_playlists_ops.cpp
    purple/purple_playlists_ops.h
    purple/purple_playlists_policy.cpp
    purple/purple_playlists_policy.h
    purple/purple_playlists_step.cpp
    purple/purple_playlists_step.h
    purple/purple_playlists_sync.cpp
    purple/purple_playlists_sync.h
    purple/purple_ogg_repair.cpp
    purple/purple_ogg_repair.h
    purple/purple_recording.cpp
    purple/purple_recording.h
    purple/purple_recording_file.cpp
    purple/purple_recording_file.h
    purple/purple_mp4_repair.cpp
    purple/purple_mp4_repair.h
    purple/purple_round_journal.cpp
    purple/purple_round_journal.h
    purple/purple_screentime.cpp
    purple/purple_screentime.h
    purple/purple_settings.cpp
    purple/purple_settings.h
    purple/purple_settings_edit.cpp
    purple/purple_settings_edit.h
    purple/purple_setting_keys.inc
    purple/purple_splice.cpp
    purple/purple_splice.h
    purple/purple_state.cpp
    purple/purple_state.h
    purple/purple_sync_auto.cpp
    purple/purple_sync_auto.h
    purple/purple_sync_auto_state.cpp
    purple/purple_sync_config_describe.cpp
    purple/purple_sync_config_describe.h
    purple/purple_sync_config_flow.cpp
    purple/purple_sync_config_flow.h
    purple/purple_sync_envelope.cpp
    purple/purple_sync_envelope.h
    purple/purple_sync_directory.cpp
    purple/purple_sync_directory.h
    purple/purple_sync_inventory.cpp
    purple/purple_sync_inventory.h
    purple/purple_sync_json.cpp
    purple/purple_sync_json.h
    purple/purple_sync_local_state.cpp
    purple/purple_sync_local_state.h
    purple/purple_sync_status.cpp
    purple/purple_sync_status.h
    purple/purple_types.h
)

target_include_directories(Telegram PRIVATE ${src_loc} ${purple_core_loc})

# toml++ is vendored as a single header rather than pulled from Homebrew, so the
# packaged build has one less keg that can shadow or conflict with another - see
# docs/mac/build.md. Scoped to the files that include it: putting a 486KB
# header-only parser on the include path of every translation unit would change
# their compile commands and force a full rebuild for no reason.
set_source_files_properties(
    ${purple_core_loc}/purple/purple_local_choice.cpp
    ${purple_core_loc}/purple/purple_media_reply_splice.cpp
    ${purple_core_loc}/purple/purple_config_diff.cpp
    ${purple_core_loc}/purple/purple_settings.cpp
    ${purple_core_loc}/purple/purple_settings_edit.cpp
    ${purple_core_loc}/purple/purple_splice.cpp
    ${purple_core_loc}/purple/purple_state.cpp
    ${src_loc}/purple/purple_sync_merge.cpp
    PROPERTIES INCLUDE_DIRECTORIES ${purple_core_loc}/tomlplusplus)

include(${CMAKE_CURRENT_LIST_DIR}/purple_version.cmake)

set(purple_sqlite_loc ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/purple_sqlite)
add_library(purple_sqlite STATIC ${purple_sqlite_loc}/purple_sqlite.c)
set_target_properties(purple_sqlite PROPERTIES C_VISIBILITY_PRESET hidden)
target_compile_definitions(purple_sqlite PRIVATE
    SQLITE_THREADSAFE=1 SQLITE_TEMP_STORE=3 SQLITE_DQS=0
    SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_SHARED_CACHE
    SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_ENABLE_API_ARMOR)
find_package(Threads REQUIRED)

set(purple_edn_loc ${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/purple_edn)
add_library(purple_edn STATIC
    ${purple_edn_loc}/src/edn.c
    ${purple_edn_loc}/src/arena.c
    ${purple_edn_loc}/src/simd.c
    ${purple_edn_loc}/src/string.c
    ${purple_edn_loc}/src/number.c
    ${purple_edn_loc}/src/character.c
    ${purple_edn_loc}/src/identifier.c
    ${purple_edn_loc}/src/symbolic.c
    ${purple_edn_loc}/src/equality.c
    ${purple_edn_loc}/src/uniqueness.c
    ${purple_edn_loc}/src/collection.c
    ${purple_edn_loc}/src/tagged.c
    ${purple_edn_loc}/src/discard.c
    ${purple_edn_loc}/src/reader.c
    ${purple_edn_loc}/src/metadata.c
    ${purple_edn_loc}/src/newline_finder.c
    ${purple_edn_loc}/src/writer.c
    ${purple_edn_loc}/src/ryu/d2s.c)
target_compile_features(purple_edn PRIVATE c_std_11)
set_target_properties(purple_edn PROPERTIES C_VISIBILITY_PRESET hidden)
target_include_directories(purple_edn PRIVATE
    ${purple_edn_loc}/include
    ${purple_edn_loc}/src)
set_source_files_properties(${src_loc}/purple/purple_keys.cpp
    PROPERTIES INCLUDE_DIRECTORIES ${purple_edn_loc}/include)
option(PURPLE_BUILD_NOTICE_TEST_PROBES "Enable the local notice test shortcuts" OFF)
if (PURPLE_BUILD_NOTICE_TEST_PROBES)
    target_sources(Telegram PRIVATE
        "$<$<NOT:$<CONFIG:Release>>:${src_loc}/test/test_purple_notices.cpp>")
    set_property(SOURCE
        "${src_loc}/purple/purple_keys.cpp"
        "${src_loc}/test/test_purple_notices.cpp"
        APPEND PROPERTY
        COMPILE_DEFINITIONS "$<$<NOT:$<CONFIG:Release>>:PURPLE_BUILD_NOTICE_TEST_PROBES>")
endif()
target_link_libraries(purple_edn PRIVATE Threads::Threads)
if (UNIX AND NOT APPLE)
    target_link_libraries(purple_edn PRIVATE m)
endif()
target_link_libraries(Telegram PRIVATE purple_edn)

target_link_libraries(purple_sqlite PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
target_link_libraries(Telegram PRIVATE purple_sqlite desktop-app::external_openssl_crypto)
if (WIN32)
    target_link_libraries(Telegram PRIVATE Advapi32)
endif()
set_source_files_properties(${src_loc}/purple/purple_archive_sqlite.cpp
    PROPERTIES INCLUDE_DIRECTORIES ${purple_sqlite_loc})
