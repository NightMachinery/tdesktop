#!/usr/bin/env python3
# Compiles one focused program under Telegram/SourceFiles/purple/tests, together
# with the production units it exercises, with the Debug recipe of an existing
# build, and runs it. Units listed here are compiled from this tree; the build
# supplies only its libraries and objects named under "objects". The recipe keeps
# the build's include roots, which its precompiled header was made from; under
# purple/run_host_gates.py they see the tree's version of every file first.
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

from voice_queue_fixture import voice_queue_include

CORE = 'purple_core'
CASES = {
    'delete-mine': {
        'program': 'delete_mine_cases.cpp',
        'units': [],
        'frameworks': ['QtCore'],
    },
    'call-collage': {
        'program': 'call_collage_cases.cpp',
        'units': [
            'purple/purple_call_collage_layout.cpp',
            'purple/purple_call_snapshot_render.cpp',
        ],
        'frameworks': ['QtCore', 'QtGui'],
        'build_libraries': ['libswscale.a'],
    },
    'notice-list-diff': {
        'program': 'notice_list_diff_cases.cpp',
        'units': [],
        'frameworks': ['QtCore'],
    },
    'transcript-book': {
        'program': 'transcript_book_cases.cpp',
        'units': ['purple/purple_transcript_book.cpp'],
        'frameworks': ['QtCore'],
    },
    'chat-palette': {
        'program': 'chat_palette_cases.cpp',
        'units': [],
        'frameworks': ['QtCore'],
    },
    'sync-merge': {
        'program': 'sync_merge_cases.cpp',
        'generated': ['sync-settings-link.inc'],
        'units': ['purple/purple_sync_merge.cpp'],
        'frameworks': ['QtCore'],
        'toml': True,
    },
    'playlist-managed-cache': {
        'program': 'playlist_managed_cache_cases.cpp',
        'units': [
            'purple/purple_playlist_streaming_source.cpp',
            'purple/purple_playlist_managed_cache.cpp',
            'purple/purple_playlist_cache_bridge.cpp',
            'purple/purple_playlist_download_registry.cpp',
            'media/streaming/media_streaming_reader.cpp',
            'media/streaming/media_streaming_loader.cpp',
            'media/streaming/media_streaming_loader_local.cpp',
        ],
        'syntax_units': [
            'purple/purple_playlist_download_desktop.cpp',
            'purple/purple_playlist_owned_transfer.cpp',
        ],
        'libraries': [
            'Telegram/lib_base/liblib_base.a',
        ],
        'objects': [
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/storage_encrypted_file.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/storage_encryption.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_binlog_reader.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_cleaner.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_compactor.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_database.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_database_object.cpp.o',
            'Telegram/lib_storage/CMakeFiles/lib_storage.dir/storage/cache/storage_cache_types.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/common/crl_common_list.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/common/crl_common_fp_exceptions.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/dispatch/crl_dispatch_semaphore.cpp.o',
        ],
        'build_libraries': [
            'libcrypto.a',
            'libxxhash.dylib',
        ],
        'frameworks': [
            'QtCore',
            'Foundation',
            'CoreFoundation',
        ],
        'link': [
            '-Wl,-dead_strip',
        ],
    },
    'playlist-download-policy': {
        'program': 'playlist_download_cases.cpp',
        'units': ['purple/purple_playlist_download_state.cpp',
            'purple/purple_playlist_download_job.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_sync_json.cpp',
            'core:purple/purple_playlists.cpp', 'core:purple/purple_playlists_local.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation'],
        'link': ['-Wl,-dead_strip'],
    },
    'playlist-owned-files': {
        'program': 'playlist_owned_file_cases.cpp',
        'units': ['purple/purple_playlist_download_state.cpp',
            'purple/purple_playlist_download_files.cpp',
            'purple/purple_sync_local_store.cpp',
            'core:purple/purple_account_files.cpp', 'core:purple/purple_local_choice.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_sync_json.cpp',
            'core:purple/purple_playlists.cpp', 'core:purple/purple_playlists_local.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation', 'AppKit'],
        'link': ['-Wl,-dead_strip'],
    },
    'sleep-timer': {
        'program': 'sleep_timer_cases.cpp',
        'units': ['purple/purple_sleep_timer_rules.cpp'],
        'syntax_units': ['purple/purple_sleep_timer.cpp', 'purple/purple_sleep_timer_ui.cpp',
            'media/player/media_player_instance.cpp', 'media/player/media_player_widget.cpp',
            'media/view/media_view_overlay_widget.cpp', 'media/view/media_view_pip.cpp'],
        'frameworks': ['QtCore'],
    },
    'playlist-player': {
        'program': 'playlist_player_cases.cpp',
        'generated': ['playlist-player-queue.inc'],
        'syntax_units': ['purple/purple_playlist_player.cpp',
            'purple/purple_playlist_song_list.cpp',
            'purple/purple_playlist_player_ui.cpp',
            'media/player/media_player_panel.cpp',
            'media/player/media_player_widget.cpp',
            'purple/purple_playlists_box.cpp',
            'purple/purple_playlist_download_box.cpp',
            'media/player/media_player_instance.cpp'],
        'units': [],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation'],
    },
    'playlists-resolver': {
        'program': 'playlists_resolver_cases.cpp',
        'syntax_units': ['purple/purple_playlists_resolver.cpp',
            'purple/purple_sync_request_sender.cpp'],
        'units': ['purple/purple_playlists_resolve_queue.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_sync_json.cpp',
            'core:purple/purple_playlists.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation', 'AppKit'],
        'link': ['-Wl,-dead_strip'],
    },
    'playlists-service': {
        'program': 'playlists_service_cases.cpp',
        'generated': ['playlists-service.inc'],
        'syntax_units': ['purple/purple_playlists_service.cpp',
            'purple/purple_config.cpp', 'main/main_account.cpp'],
        'units': ['purple/purple_playlist_download_worker.cpp',
            'purple/purple_playlist_download_state.cpp',
            'purple/purple_playlist_download_files.cpp',
            'purple/purple_playlist_download_registry.cpp',
            'purple/purple_playlists_worker.cpp', 'purple/purple_playlists_store.cpp',
            'purple/purple_playlist_folders.cpp',
            'purple/purple_sync_local_store.cpp', 'core:purple/purple_account_files.cpp',
            'core:purple/purple_local_choice.cpp', 'core:purple/purple_peer_token.cpp',
            'core:purple/purple_sync_json.cpp', 'core:purple/purple_playlists.cpp',
            'core:purple/purple_playlists_local.cpp', 'core:purple/purple_playlists_ops.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'objects': [
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/crl_object_on_thread.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/common/crl_common_list.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/common/crl_common_fp_exceptions.cpp.o',
            'Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/dispatch/crl_dispatch_semaphore.cpp.o'],
        'frameworks': ['QtCore', 'Foundation', 'AppKit', 'CoreFoundation'],
        'link': ['-Wl,-dead_strip'],
    },
    'playlists-store': {
        'program': 'playlists_store_cases.cpp',
        'units': ['purple/purple_playlists_store.cpp', 'purple/purple_sync_local_store.cpp',
            'core:purple/purple_account_files.cpp', 'core:purple/purple_local_choice.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_sync_json.cpp',
            'core:purple/purple_playlists.cpp', 'core:purple/purple_playlists_local.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation', 'AppKit'],
        'link': ['-Wl,-dead_strip'],
    },
    'music-listening': {
        'program': 'music_listening_cases.cpp',
        'generated': ['music-listening-tracker.inc'],
        'syntax_units': ['media/player/media_player_listen_tracker.cpp',
            'purple/purple_music_listening_settings.cpp', 'purple/purple_media_playback.cpp'],
        'units': ['purple/purple_music_listening_privacy.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation', 'AppKit'],
    },
    'music-diagnostics': {
        'program': 'music_diagnostics_cases.cpp',
        'generated': ['music-song-file.inc'],
        'syntax_units': ['purple/purple_music_source_roster.cpp',
            'purple/purple_music_index_service.cpp', 'purple/purple_music_scanner.cpp',
            'purple/purple_music_section.cpp'],
        'units': ['purple/purple_music_diagnostics.cpp'],
        'objects': ['Telegram/CMakeFiles/td_scheme.dir/gen/scheme.cpp.o',
            'Telegram/lib_tl/CMakeFiles/lib_tl.dir/tl/tl_basic_types.cpp.o',
            'Telegram/CMakeFiles/td_ui.dir/SourceFiles/core/mime_type.cpp.o'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'Foundation', 'AppKit'],
    },
    'translation-exclusion': {
        'program': 'translation_exclusion_cases.cpp',
        'syntax_units': ['purple/purple_translation_policy.cpp',
            'purple/purple_chat_menus.cpp',
            'history/view/history_view_translate_bar.cpp',
            'history/view/history_view_translate_tracker.cpp'],
        'units': [],
        'libraries': [],
        'frameworks': ['QtCore'],
    },
    'low-data': {
        'program': 'low_data_cases.cpp',
        'syntax_units': ['purple/purple_low_data.cpp',
            'purple/purple_tunnel.cpp',
            'purple/purple_tunnel_socket.cpp',
            'mtproto/connection_tcp.cpp',
            'mtproto/mtp_instance.cpp',
            'mtproto/session_private.cpp',
            'data/data_auto_download.cpp',
            'data/data_cloud_file.cpp',
            'api/api_updates.cpp'],
        'units': ['purple/purple_low_data_file.cpp'],
        'libraries': [],
        'frameworks': ['QtCore'],
    },
    'proxy-file': {
        'program': 'proxy_file_cases.cpp',
        'syntax_units': ['purple/purple_proxy_file.cpp',
            'core/proxy_rotation_manager.cpp',
            'core/application.cpp'],
        'units': ['purple/purple_proxy_file_rules.cpp'],
        'libraries': [],
        'frameworks': ['QtCore'],
    },
    'search-pins': {
        'program': 'search_pins_cases.cpp',
        'syntax_units': ['purple/purple_search_pins.cpp',
            'dialogs/ui/top_peers_strip.cpp',
            'dialogs/ui/dialogs_suggestions.cpp',
            'settings/sections/settings_privacy_security.cpp'],
        'units': [],
        'libraries': [],
        'frameworks': ['QtCore'],
    },
    'sync-auto-service': {
        'program': 'sync_auto_service_cases.cpp',
        'generated': ['sync-auto-service.inc', 'sync-setup-status.inc', 'sync-first-use-boundary.inc', 'sync-pickup.inc'],
        'syntax_units': ['purple/purple_sync_auto_service.cpp', 'purple/purple_sync_setup_box.cpp'],
        'units': [],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation', 'AppKit'],
    },

    'peek-file': {
        'program': 'peek_file_cases.cpp',
        'units': ['purple/purple_config_file.cpp'],
        'frameworks': ['QtCore'],
    },
    'peek-admission': {
        'program': 'peek_admission_cases.cpp',
        'units': ['purple/purple_account_config.cpp', 'purple/purple_config_file.cpp', 'purple/purple_wait_gate.cpp', CORE],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets'],
    },
    'account-routing-file': {
        'program': 'account_routing_file_cases.cpp',
        'units': ['purple/purple_account_config.cpp', 'purple/purple_config_file.cpp', 'purple/purple_sync_config_history.cpp',
            'purple/purple_sync_local_store.cpp', 'purple/purple_sync_account_recovery.cpp', 'purple/purple_sync_config_review.cpp', CORE],
        'frameworks': ['QtCore'],
    },
    'settings-editor': {
        'program': 'settings_editor_cases.cpp',
        'units': ['purple/purple_account_config.cpp', 'purple/purple_config_file.cpp',
            'purple/purple_settings_editor.cpp', 'purple/purple_settings_structures.cpp', CORE],
        'frameworks': ['QtCore'],
    },
    'settings-tree': {
        'program': 'settings_tree_cases.cpp',
        'units': ['purple/purple_settings_tree.cpp', 'core:purple/purple_settings.cpp',
            'core:purple/purple_settings_edit.cpp', 'core:purple/purple_media_reply.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_local_choice.cpp'],
        'syntax_units': ['purple/tests/settings_color_sheet_fixture.cpp'],
        'frameworks': ['QtCore', 'QtGui'],
    },
    'settings-drafts': {
        'program': 'settings_draft_cases.cpp',
        'units': [],
        'frameworks': ['QtCore'],
    },
    'settings-structures': {
        'program': 'settings_structure_cases.cpp',
        'units': ['purple/purple_settings_structures.cpp', 'core:purple/purple_settings.cpp',
            'core:purple/purple_settings_edit.cpp', 'core:purple/purple_media_reply.cpp',
            'core:purple/purple_peer_token.cpp', 'core:purple/purple_config_diff.cpp',
            'core:purple/purple_local_choice.cpp'],
        'frameworks': ['QtCore'],
    },
    'customize-keymap': {
        'program': 'customize_keymap_cases.cpp',
        'units': [],
        'generated': ['customize-keymap.inc'],
        'libraries': ['Telegram/libpurple_edn.a'],
        'frameworks': ['QtCore', 'QtGui'],
    },
    'copy-html': {
        'program': 'copy_html_cases.cpp',
        'units': ['purple/purple_clipboard_html.cpp'],
        'objects': ['Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/dispatch/crl_dispatch_async.cpp.o'],
        'build_libraries': ['libcrypto.a', 'libxxhash.dylib'],
        'libraries': ['Telegram/lib_ui/liblib_ui.a', 'Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'QtSvg', 'Foundation', 'AppKit', 'Metal'],
        'link': ['-lobjc'],
    },
    'copy-article': {
        # The real ordinary formatter and article writer over the real RichPage
        # model, lib_ui text and the IV inline-object and link codecs.
        'program': 'copy_article_cases.cpp',
        'units': ['purple/purple_article_markdown.cpp', 'purple/purple_copy.cpp'],
        'objects': ['Telegram/CMakeFiles/td_iv.dir/SourceFiles/iv/markdown/iv_markdown_prepare_serialize.cpp.o',
            'Telegram/CMakeFiles/Telegram.dir/SourceFiles/iv/iv_rich_page.cpp.o',
            'Telegram/CMakeFiles/Telegram.dir/SourceFiles/iv/iv_rich_page_quote.cpp.o'],
        'libraries': ['Telegram/lib_ui/liblib_ui.a', 'Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation'],
        'link': ['-lobjc'],
    },
    'webp-paste': {
        # The marked-WebP reader and both paste routes, with the attach,
        # sticker and editor pieces they rely on taken verbatim from production
        # (see slices below). The program writes only to a pasteboard it creates
        # with a unique name, never to the general one.
        'program': 'webp_paste_cases.mm',
        'units': ['purple/purple_webp_paste.cpp', 'purple/purple_webp_paste_mac.mm', 'purple/purple_webp_paste_route.cpp',
            'core:purple/purple_sync_json.cpp', 'slice:attach-lifetime', 'slice:sticker-dimensions', 'slice:photo-lifetime'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'QtNetwork', 'AppKit'],
        'arguments': ['{fixtures}/emoji.webp', '{fixtures}/emoji.png'],
    },
    'webp-paste-flow': {
        'program': 'webp_paste_flow_cases.cpp',
        'units': ['purple/purple_webp_paste.cpp', 'purple/purple_webp_paste_mac.mm', 'purple/purple_webp_paste_route.cpp',
            'core:purple/purple_sync_json.cpp', 'slice:attach-lifetime', 'slice:sticker-dimensions', 'slice:photo-lifetime',
            'ui/chat/attach/attach_send_files_way.cpp'],
        'generated': ['webp-paste-flow.inc'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'QtNetwork', 'AppKit'],
        'arguments': ['{fixtures}/emoji.webp'],
    },
    'sync-diag': {
        'program': 'sync_diag_cases.cpp',
        'units': ['purple/purple_sync_diag.cpp'],
        'frameworks': ['QtCore'],
    },
    'sync-magic-chat': {
        'program': 'sync_magic_chat_cases.cpp',
        'units': ['purple/purple_sync_magic_chat.cpp', 'purple/purple_sync_diag.cpp', CORE],
        'frameworks': ['QtCore'],
    },
    'storage-passcode': {
        # The Persian-keyboard passcode decision that storage_domain.cpp's
        # derivation hook makes, over the real purple-core mapper.
        'program': 'storage_passcode_cases.cpp',
        'units': ['purple/purple_storage_passcode.cpp', 'core:purple/purple_passcode.cpp'],
        'frameworks': ['QtCore'],
    },
    'emoji-export': {
        'program': 'emoji_export_cases.cpp',
        'units': ['purple/purple_emoji_export_store.cpp', 'purple/purple_emoji_large.cpp', 'purple/purple_emoji_large_store.cpp', 'purple/purple_emoji_export_queue.cpp', 'purple/purple_emoji_export_worker.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation'],
        'link': ['-lobjc'],
    },
    'emoji-export-async': {
        'program': 'emoji_export_async_cases.cpp',
        'units': ['purple/purple_emoji_export_store.cpp', 'purple/purple_emoji_large.cpp', 'purple/purple_emoji_large_store.cpp', 'purple/purple_emoji_export_queue.cpp', 'purple/purple_emoji_export_worker.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation'],
        'link': ['-lobjc'],
    },
    'emoji-export-shutdown': {
        # The worker is compiled with its condition variable replaced by the
        # program's instrumented one, as the shutdown cases require.
        'program': 'emoji_export_shutdown_cases.cpp',
        'units': ['purple/purple_emoji_export_store.cpp', 'purple/purple_emoji_large.cpp', 'purple/purple_emoji_large_store.cpp', 'purple/purple_emoji_export_worker.cpp'],
        'shim': {'header': 'purple/purple_emoji_export_worker.h', 'prefix': '#include "purple/tests/emoji_export_shutdown_cv.h"\n',
            'replace': ['std::condition_variable _ready;', 'Purple::Tests::EmojiShutdownCondition _ready;']},
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation'],
        'link': ['-lobjc'],
    },
    'media-restart': {
        'program': 'media_restart_cases.cpp',
        'units': ['purple/purple_media_rules.cpp'],
        'frameworks': ['QtCore'],
    },
    'media-restart-fifo': {
        'program': 'media_restart_fifo_cases.cpp',
        'units': ['purple/purple_media_restart.cpp', 'purple/purple_media_rules.cpp', 'data/data_audio_msg_id.cpp',
            '../lib_ui/ui/click_handler.cpp', '../lib_crl/crl/dispatch/crl_dispatch_async.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'Foundation', 'CoreFoundation'],
        'link': ['-lobjc'],
    },
    'media-size': {
        'program': 'media_size_cases.cpp',
        'units': ['purple/purple_media_rules.cpp'],
        'frameworks': ['QtCore'],
    },
    'recording': {
        # F9's seek step and clamping, and F10's encrypted files, voice
        # mirror, manifest and voice recovery over purple-core's Ogg finaliser.
        'program': 'recording_cases.cpp',
        'units': ['purple/purple_seek_rules.cpp', 'purple/purple_recording_crypt.cpp', 'purple/purple_recording_mirror.cpp',
            'purple/purple_recording_registry.cpp', 'purple/purple_recording_recovery.cpp',
            'core:purple/purple_ogg_repair.cpp', 'core:purple/purple_recording_file.cpp'],
        'build_libraries': ['libcrypto.a'],
        'frameworks': ['QtCore'],
    },
    'recording-bin': {
        'program': 'recording_bin_cases.cpp',
        'syntax_units': ['purple/purple_media_seek.cpp', 'purple/purple_recording_dock.cpp', 'purple/purple_round_recording.cpp'],
        'generated': ['recording-bin.inc'],
        'units': ['ui/text/format_values.cpp', '../lib_crl/crl/dispatch/crl_dispatch_async.cpp'],
        'build_libraries': ['libcrypto.a', 'libxxhash.dylib'],
        'libraries': ['Telegram/lib_ui/liblib_ui.a', 'Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'QtSvg', 'QtTest', 'Foundation', 'AppKit', 'Metal'],
        'link': ['-lobjc'],
    },
    'recording-store-startup': {
        'program': 'recording_store_startup_cases.cpp',
        'units': [],
        'generated': ['recording-store-startup.inc'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation'],
    },
    'music-progress': {
        'program': 'music_progress_cases.cpp',
        'units': ['ui/widgets/continuous_sliders.cpp'],
        'objects': ['Telegram/lib_crl/CMakeFiles/lib_crl.dir/crl/dispatch/crl_dispatch_async.cpp.o'],
        'build_libraries': ['libcrypto.a', 'libxxhash.dylib'],
        'libraries': ['Telegram/lib_ui/liblib_ui.a', 'Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'QtGui', 'QtWidgets', 'QtSvg', 'QtTest', 'Foundation', 'AppKit', 'Metal'],
        'link': ['-lobjc'],
    },
    'recording-round': {
        # F10's round copy, remux, repair rebuild and AAC measure over the
        # build's own FFmpeg, on a round encoded at test time.
        'program': 'recording_round_cases.cpp',
        'generated': ['recording-round-encoder.inc'],
        'units': ['purple/purple_recording_round_media.cpp', 'purple/purple_recording_crypt.cpp',
            'purple/purple_recording_recovery.cpp', 'purple/purple_recording_registry.cpp',
            'core:purple/purple_mp4_repair.cpp', 'core:purple/purple_round_journal.cpp',
            'core:purple/purple_ogg_repair.cpp', 'core:purple/purple_recording_file.cpp'],
        'build_libraries': ['libavformat.a', 'libavcodec.a', 'libswresample.a', 'libavutil.a', '?libopenh264.a', 'libcrypto.a'],
        'frameworks': ['QtCore', 'VideoToolbox', 'AudioToolbox', 'CoreMedia', 'CoreVideo', 'CoreFoundation', 'CoreServices', 'Security'],
        'link': ['-lz', '-lbz2', '-liconv', '-lc++'],
    },
    'voice-queue': {
        # Captured policy and literal native/bridge control flow, with typed ports.
        'program': 'voice_queue_cases.cpp',
        'generated': ['voice-queue-bridge.inc'],
        'build_libraries': ['libcrypto.a'],
        'syntax_units': ['purple/purple_voice_queue.cpp', 'purple/purple_playlist_player.cpp',
            'media/player/media_player_instance.cpp'],
        'units': ['purple/purple_voice_queue_rules.cpp', 'core:purple/purple_playback.cpp'],
        'libraries': ['Telegram/lib_base/liblib_base.a'],
        'frameworks': ['QtCore', 'Foundation'],
    },
}



def function(text, signature):
    # The definition that starts at signature, through its matching brace.
    start = text.index(signature)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


def playlists_service_include(sources):
    source = (sources / 'purple/purple_playlists_service.cpp').read_text()
    return source[source.index('namespace Purple {'):]


def music_song_file_include(sources):
    text = (sources / 'purple/purple_music_index_service.cpp').read_text()
    return '\n'.join([function(text, 'struct SongFile {') + ';',
        function(text, '[[nodiscard]] QString SongFileName('),
        function(text, '[[nodiscard]] std::optional<SongFile> ReadSongFile(')]) + '\n'


def music_listening_include(sources):
    text = (sources / 'media/player/media_player_listen_tracker.cpp').read_text()
    start = text.index('MusicListenTracker::MusicListenTracker()')
    end = text.index('void MusicListenTracker::update(', start)
    result = text[start:end]
    for signature in ['void MusicListenTracker::update(', 'void MusicListenTracker::finalize(',
            'void MusicListenTracker::report(', 'void MusicListenTracker::pauseTimedOut(']:
        result += function(text, signature) + '\n'
    start = text.index('constexpr auto kReportDurationSecondsMin = ')
    constant = text[start:text.index(';', start) + 1]
    return ('namespace Media::Player {\n' + constant + '\n'
        + result.replace('crl::now()', 'ClockNow()') + '\n}\n')


def playlist_player_queue_include(sources):
    """Extract actual order, bounded traversal, cursor and handoff helpers."""
    text = (sources / 'purple/purple_playlist_player.cpp').read_text()
    start = text.index('constexpr auto kResolveWindow = ')
    end = text.index('class PlaylistPlayback final', start)
    return text[start:end]


def slices(sources):
    # Production definitions compiled on their own, so that the WebP cases need
    # neither the whole attach and editor units nor what those pull in.
    attach = (sources / 'ui/chat/attach/attach_prepare.cpp').read_text()
    start = attach.index('PreparedFile::PreparedFile(const QString &path)')
    types = (sources / 'data/data_types.cpp').read_text()
    editor = (sources / 'editor/photo_editor_common.cpp').read_text()
    return {
        'attach-lifetime': '#include "ui/chat/attach/attach_prepare.h"\n#include <QtCore/QFileInfo>\nnamespace Ui {\n'
            + attach[start:attach.index('bool PreparedFile::canBeInAlbumType', start)] + '\n}\n',
        'sticker-dimensions': '#include "media/media_common.h"\n' + function(types, 'bool GoodStickerDimensions(') + '\n',
        'photo-lifetime': '#include "editor/photo_editor_common.h"\n#include "editor/scene/scene.h"\nnamespace Editor {\n'
            + function(editor, 'PhotoModifications::~PhotoModifications()') + '\n}\n',
    }




def sync_settings_link_include(sources):
    text = (sources / 'purple/purple_sync_magic_service.cpp').read_text()
    return function(text, 'bool SyncMagicSettingsUnlinked(') + '\n'


def sync_setup_status_include(sources):
    text = (sources / 'purple/purple_sync_setup_box.cpp').read_text()
    result = function(text, 'void RefreshFirstUseStatus(')
    body = function(text, 'const auto updateAutomatic = [=] ')
    start = text.index('rpl::merge(', text.index(body) + len(body))
    close = '}, box->lifetime());'
    subscription = text[start:text.index(close, start) + len(close)]
    for stream in ['AutomaticSettingsSyncChanges()', 'SettingsChanges()', 'SyncChatStatusChanges()']:
        assert stream in subscription
    assert subscription.count('rpl::on_next(') == 1
    result += ('\nvoid RegisterStatus(Box *box, SetupBoxState *state, SyncRow *automatic, '
        'Fn<void()> updateChat, Fn<void()> updateHistory) {\n')
    result += body + ';\n' + subscription.replace('crl::on_main(', 'OnMain(') + '\n}\n'
    result += '\nvoid RegisterStatusRefresh(SetupBoxState *state, SyncRow *automatic) { ' + body + '; updateAutomatic(); }\n'
    refresh = function(text, 'void RefreshButtons(')
    block = function(refresh, 'if (!available && !busy && state.selectedSession)')
    result += '\nvoid RefreshUnavailable(SetupBoxState &state) { const auto available = SelectedAvailable(state); const auto busy = Busy(state); ' + block + ' }\n'
    result += '\nvoid RefreshAuxiliary(SetupBoxState &state) {' + ('if (state.refreshAuxiliary) { state.refreshAuxiliary(); }' if 'state.refreshAuxiliary' in refresh else '') + '}\n'
    return result

def sync_auto_service_include(sources):
    text = (sources / 'purple/purple_sync_auto_service.cpp').read_text()
    signatures = ['void AutoSession::RetireBackstop(', 'bool AutoSession::BackstopCurrent(',
        'void AutoSession::RefreshBackstop(', 'void AutoSession::Backstop(']
    if signatures[0] in text:
        result = '\n'.join(function(text, signature) for signature in signatures)
    else:
        result = ('void AutoSession::RetireBackstop() {}\nvoid AutoSession::RefreshBackstop() {}\n'
            'bool AutoSession::BackstopCurrent() const { return false; }\nvoid AutoSession::Backstop(uint64_t) {}\n')
    event = function(text, 'bool AutoSession::Event(')
    result += '\nconstexpr auto EventRefreshesBackstop = ' + ('true' if 'gsl::finally([=] { RefreshBackstop(); })' in event else 'false') + ';\n'
    for signature in ['AutoSession &For(', 'void StartAutomaticSettingsSync(',
            'void TriggerAutomaticSettingsSync(', 'bool SetAutomaticSettingsSync(']:
        result += function(text, signature) + '\n'
    return result.replace('Main::Session', 'Session').replace('crl::on_main(', 'OnMain(').replace('crl::now()', 'ClockNow()').replace('MTP::Instance', 'void')

def sync_pickup_include(sources):
    text = (sources / 'purple/purple_sync_auto_service.cpp').read_text()
    return function(text, 'void AutoSession::Pickup(')

def sync_first_use_boundary_include(sources):
    text = (sources / 'purple/purple_sync_auto_service.cpp').read_text()
    result = function(text, 'void AutoSession::FirstUse(') + '\n' + function(text, 'bool AutoSession::NoStateEvent(')
    for signature, fallback in [('bool AutoSession::FirstUseCurrent(', 'bool AutoSession::FirstUseCurrent(uint64_t) const { return true; }'),
            ('void AutoSession::CancelAutomaticFirstUse(', 'void AutoSession::CancelAutomaticFirstUse() {}')]:
        result += '\n' + (function(text, signature) if signature in text else fallback)
    result += '\nconstexpr auto DisableCancelsFirstUse = ' + ('true' if 'CancelAutomaticFirstUse();' in function(text, 'bool AutoSession::Event(') else 'false') + ';\n'
    publish = function(text, 'void AutoSession::FirstUsePublish(')
    guard = function(publish, '[weak, chat')
    result += '\nFn<bool()> PublishGuard(AutoSession *self) { const auto weak = base::make_weak(self); const auto chat = 1; const auto epoch = self->_firstEpoch; return ' + guard + '; }\n'
    joined = function(text, 'void AutoSession::FirstUseJoined(')
    prefix = joined[joined.index('{') + 1:joined.index('const auto session =')]
    result += '\nvoid AutoSession::ApplyBoundary() {' + prefix + ' ++applies; }\n'
    finished = function(text, 'void AutoSession::FirstUseFinish(')
    success = function(finished, 'if (target && (outcome == SyncFirstUseOutcome::Published')
    result += '\nvoid AutoSession::FinishSuccessBoundary() { const auto session = _session.get(); const auto target = AccountSyncInspectionTarget(session); const auto outcome = SyncFirstUseOutcome::Joined; ' + success + '}\n'
    return result.replace('Main::Session', 'Session').replace('crl::on_main(', 'OnMain(')

def recording_startup_include(sources):
    store = (sources / 'purple/purple_recording_store.cpp').read_text()
    return '\n'.join(function(store, signature) for signature in (
        'void Refresh()', 'void StartRecordingStore()', 'bool RecordingStoreAvailable()'))


def recording_encoder_include(sources):
    native = (sources / 'ui/controls/round_video_recorder.cpp').read_text()
    body = function(native, 'bool RoundVideoRecorder::Private::initVideo()')
    start = body.index('\t_videoCodec->codec_id =')
    end = body.index('\n\tauto error =', start)
    setup = body[start:end].replace('_videoCodec.get()', 'video').replace('_videoCodec', 'video')
    constants = []
    for name in ('kVideoFrameRate', 'kVideoBitRate'):
        begin = native.index(f'constexpr auto {name} =')
        constants.append(native[begin:native.index(';', begin) + 1])
    return '\n'.join([
        *constants,
        'bool ConfigureNativeVideo(AVCodecContext *video, const AVCodec *videoCodec) {',
        setup,
        'return true;',
        '}',
        '',
    ])


def flow_include(sources):
    # The confirmation-flow pieces webp_paste_flow_cases.cpp checks, each taken
    # from its production file, with the box and peer around them replaced by
    # the probes it needs.
    read = lambda relative: (sources / relative).read_text()
    attach = read('ui/chat/attach/attach_prepare.cpp')
    ui = 'namespace Ui {\nconstexpr auto kMaxAlbumCount = 10;\n' + function(attach, 'struct GroupRange {') + ';\n'
    for signature in ['[[nodiscard]] AlbumType GroupTypeForFile(', '[[nodiscard]] bool SendsAnimationAsGif(',
            'bool PreparedFile::sendsVideoAsGif()', '[[nodiscard]] std::vector<GroupRange> GroupRanges(',
            'bool PreparedList::canBeSentInSlowmode()', 'bool PreparedList::canBeSentInSlowmodeWith(', 'std::vector<PreparedGroup> DivideByGroups(',
            'bool PreparedFile::isSticker()', 'AlbumType PreparedFile::albumType(', 'bool CanBeInAlbumType(',
            'bool PreparedFile::canBeInAlbumType(', 'bool PreparedList::canAddCaption(']:
        ui += function(attach, signature) + '\n'
    ui += '}\n'
    core = 'namespace Core {\n' + ''.join(function(read('core/mime_type.cpp'), signature) + '\n'
        for signature in ['bool IsMimeStickerAnimated(', 'bool IsMimeSticker(']) + '}\n'
    # The probes never give an image a paint scene, so upstream's animated
    # sticker composition is cut out of the slice with the editor scene it needs.
    apply = function(read('storage/storage_media_prepare.cpp'), 'bool ApplyModifications(')
    animated = apply.index('\t\tconst auto &scene = image->modifications.paint;')
    apply = apply[:animated] + apply[apply.index('\t\timage->data = Editor::ImageModified(', animated):]
    apply = apply.replace(function(apply, '\t\tif (file.animationJob) {'), '', 1)
    storage = ('namespace Storage {using Ui::PreparedList; using Ui::PreparedFile; using Image=Ui::PreparedFileInformation::Image;\n'
        + apply + '\n}\n')
    editor = """namespace Editor {
bool PhotoModifications::empty() const {return !angle && !flipped && !crop.isValid() && !paint;}
PhotoModifications::operator bool() const {return !empty();}
QImage ImageModified(QImage image,const PhotoModifications &mods) {return mods.crop.isValid()?image.copy(mods.crop):image;}
}
"""
    body = function(read('editor/photo_editor_layer_widget.cpp'), 'void OpenWithPreparedFile(')
    prefix = body[body.index('\tusing ImageInfo'):body.index('\n\tsideLimit =')]
    probes = """bool ProbeEditorAdmission(Ui::PreparedFile &input) {
 auto admitted=true; auto file=&input;
 const auto doneCallback=[&](bool ok) {admitted=ok;};
 const auto run=[&] {
""" + prefix + """
}; run(); return admitted;
}
"""
    box = read('boxes/send_files_box.cpp')
    start = box.index('const auto canOpenPhotoEditor =')
    condition = box[start:box.index(';', start) + 1].replace('_sendWay.current().sendImagesAsPhotos()', 'compress')
    probes += 'bool ProbeContextEditor(const Ui::PreparedFile &file,bool compress) {\nconst auto compressed=compress;\n' + condition + ' return canOpenPhotoEditor;\n}\n'
    preview = function(read('ui/chat/attach/attach_abstract_single_media_preview.cpp'), 'bool AbstractSingleMediaPreview::isPhoto() const')
    background = function(read('ui/chat/attach/attach_single_media_preview.cpp'), 'bool SingleMediaPreview::drawBackground() const')
    probes += 'bool ProbePreviewBackground(bool _sticker) ' + background[background.index('{'):] + '\n'
    probes += ('bool ProbePreviewPhoto(bool background,bool ready,bool _animated) '
        + preview[preview.index('{'):].replace('drawBackground()', 'background').replace('isAnimatedPreviewReady()', 'ready') + '\n')
    permission = read('data/data_chat_participant_status.cpp')
    end = permission.index('&& bundle.groups.size() > 1)')
    start = permission.rfind('if (', 0, end)
    condition = permission[start + 4:end + len('&& bundle.groups.size() > 1')].replace('!ignoreRestrictions', 'true').replace('peer->slowmodeApplied()', 'true')
    probes += 'bool ProbeFinalSlowmode(const Ui::PreparedBundle &bundle) {return ' + condition + ';}\n'
    probes += """struct ProbeWay {
 Ui::SendFilesWay value;
 Ui::SendFilesWay current() const {return value;}
 void operator=(Ui::SendFilesWay next) {value=next;}
};
struct ProbeConfirmation {
 Ui::PreparedList _list;
 SendFilesLimits _limits=SendFilesAllow::OnlyOne;
 ProbeWay _sendWay;
 bool checkWithWay(Ui::SendFilesWay) {return true;}
 void addFile(Ui::PreparedFile &&file);
};
"""
    probes += function(box, 'void SendFilesBox::addFile(').replace('SendFilesBox::addFile', 'ProbeConfirmation::addFile') + '\n'
    return '#include "core/mime_type.h"\n#include "editor/photo_editor_common.h"\n#include "media/media_video_encode.h"\n' + core + ui + editor + storage + probes


# A synthetic sticker for the WebP cases: 512 by 512 with a transparent
# border, written as WebP and PNG by Qt's own image plugins.
FIXTURE = r"""#include <QtGui/QGuiApplication>
#include <QtGui/QImage>
#include <QtGui/QPainter>
int main(int argc, char **argv) {
	auto app = QGuiApplication(argc, argv);
	auto image = QImage(512, 512, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	auto painter = QPainter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setBrush(QColor(128, 64, 192, 220));
	painter.setPen(Qt::NoPen);
	painter.drawEllipse(QRectF(48, 48, 416, 416));
	painter.end();
	return image.save(QString::fromLocal8Bit(argv[1]), "WEBP", 100) && image.save(QString::fromLocal8Bit(argv[2]), "PNG") ? 0 : 1;
}
"""


def recording_controls_include(sources):
    dock = (sources / 'purple/purple_recording_dock.cpp').read_text()
    strip = function(dock, 'class Strip final')
    stock = 'Ui::LinkButton _title, _pause, _preview, _send, _discard;' in strip
    fields = ('Ui::LinkButton _title, _pause, _preview, _send, _discard;' if stock
        else 'QLabel _title; QPushButton _pause, _preview, _send, _discard;')
    names = ['_title', '_pause', '_preview', '_send', '_discard']
    init = ', '.join(name + '(this' + (', QString()' if stock else '') + ')' for name in names)
    layout = function(strip, 'void resizeEvent(')
    if 'void layoutButtons()' in strip:
        layout += '\n' + function(dock, 'void Strip::layoutButtons(').replace('Strip::layoutButtons', 'layoutButtons')
    refresh = function(strip, 'void refresh()')
    refresh_layout = 'layoutButtons();' if 'layoutButtons();' in refresh else ''
    disable = refresh[refresh.index('for (const auto button : { &_pause, &_preview, &_send, &_discard })'):
        refresh.index('\n\t\tlayoutButtons();')]
    wiring = '\n'.join(line.strip() for line in strip.splitlines() if '.setClickedCallback(' in line)
    paint = function(strip, 'paintRequest() | rpl::on_next([=] ') + ', lifetime());'
    enable_helper = (function(dock, 'void SetStripActionEnabled(') + '\n'
        if 'void SetStripActionEnabled(' in dock else '')

    result = (enable_helper + 'class StripLayoutProbe final : public Ui::RpWidget {\npublic:\n'
        'StripLayoutProbe() : RpWidget(nullptr), ' + init + ' { ' + wiring + paint + ' }\n'
        'void applyInputState() { const auto &dock = TheDock(); ' + disable + ' }\n'
        'void labels(const QString &text) { ' + ' '.join(name + '.setText(text);' for name in names)
        + refresh_layout + ' }\n'
        'std::array<QWidget*, 5> controls() { return { &_title, &_pause, &_preview, &_send, &_discard }; }\n'
        + layout + '\nprivate:\n' + fields + '\n};\n')
    round_source = (sources / 'purple/purple_round_recording.cpp').read_text()
    place = function(round_source, 'void Place(')
    block = function(place, 'if (state->pauseButton)')
    icon = 'Ui::IconButton *pauseButton' in round_source
    button_type = 'Ui::IconButton' if icon else 'QPushButton'
    construct = ('new Ui::IconButton(this, st::defaultIconButton)' if icon
        else 'new QPushButton(QString(), this)')
    result += ('class BubbleControlsProbe final : public Ui::RpWidget {\npublic:\n'
        'BubbleControlsProbe() : RpWidget(nullptr), pauseButton(' + construct
        + '), cameraButton(' + construct + ') {}\n'
        'void place() { const auto side = width(); const auto state = this; ' + block + ' }\n'
        + button_type + ' *pauseButton, *cameraButton;\n};\n')
    return result

def recording_bin_include(sources):
    text = (sources / 'purple/purple_recording_bin_box.cpp').read_text()
    result = text[text.index('class BinActions final'):text.index('[[nodiscard]] QString MarkText(')]
    result += text[text.index('Ui::LinkButton *BinActions::add('):text.index('void AddItem(')]
    seek = (sources / 'purple/purple_media_seek.cpp').read_text()
    result += function(seek, '[[nodiscard]] QString SeekText(') + '\n'
    result += recording_controls_include(sources)
    return result.replace('st::boxLabel', 'st::defaultFlatLabel').replace(
        'st::boxRowPadding', 'QMargins(8, 8, 8, 8)')


def customize_keymap_include(sources):
    keys = (sources / 'purple/purple_keys.cpp').read_text()
    modifiers = keys[keys.rindex('#ifdef Q_OS_MAC', 0, keys.index('constexpr auto kCtrl =')):
        keys.index('rpl::event_stream<bool> EnabledChanges')]
    action_start = keys.index('enum class Action {')
    actions = keys[action_start:keys.index('\n};', action_start) + len('\n};')] + '\n'
    catalog_start = keys.index('const Command kCommands[]')
    catalog_end = keys.index('using Chord', catalog_start)
    commands = re.findall(r'\{ Action::(\w+), "([a-z0-9-]+)"', keys[catalog_start:catalog_end])
    catalog = 'struct Command { Action action; const char *id; };\nconst Command kCommands[] = {\n'
    catalog += ''.join(f'\t{{ Action::{action}, "{name}" }},\n' for action, name in commands)
    catalog += '};\n'
    predicate = keys.index('bool IsCallSnapshotAction(')
    catalog += keys[predicate:keys.index('\n}\n', predicate) + len('\n}\n')]
    parser = keys[catalog_end:keys.index('int KeyStroke(', catalog_end)]
    parser += keys[keys.index('const Command &FindCommand(', catalog_end):
        keys.index('constexpr auto kStarterKeysTemplate')]
    fixture = (sources.parent / 'Resources/purple/default-keys.edn').read_text()
    return modifiers + actions + catalog + parser + 'constexpr auto Bundled = R"EDN(' + fixture + ')EDN";\n'


parser = argparse.ArgumentParser()
parser.add_argument('--build-dir', type=Path, required=True)
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--case', choices=sorted(CASES), required=True)
args = parser.parse_args()
case = CASES[args.case]
repo = Path(__file__).resolve().parent.parent
sources = repo / 'Telegram/SourceFiles'
build = args.build_dir.resolve()
owned = tempfile.TemporaryDirectory(prefix='purple-cases.') if not args.output_dir else None
work = args.output_dir.resolve() if args.output_dir else Path(owned.name)
work.mkdir(parents=True, exist_ok=True)

target = 'Telegram/CMakeFiles/Telegram.dir/SourceFiles/purple/purple_config_file.cpp.o'
recipes = subprocess.check_output(['ninja', '-C', str(build), '-t', 'commands', target], text=True)
recipe = next(shlex.split(line) for line in recipes.splitlines() if ' -c ' in line
    and shlex.split(line)[shlex.split(line).index('-c') + 1].endswith('/purple_config_file.cpp'))


def flags_of(recipe):
    result, skip = [], False
    for value in recipe[1:]:
        if skip:
            skip = False
        elif value in ('-o', '-MF', '-MT', '-c'):
            skip = True
        elif value not in ('-MD', '-MMD') and not value.startswith(('-g', '-DLANG_KEYS_SUBSET=')):
            result.append(value)
    return result


flags = {'.cpp': flags_of(recipe)}
if any(unit.endswith('.mm') for unit in [*case['units'], case['program']]):
    # Objective-C++ units take the recipe, and precompiled header, of one.
    native = 'Telegram/CMakeFiles/Telegram.dir/SourceFiles/purple/purple_webp_paste_mac.mm.o'
    lines = subprocess.check_output(['ninja', '-C', str(build), '-t', 'commands', native], text=True).splitlines()
    flags['.mm'] = flags_of(next(shlex.split(line) for line in lines if ' -c ' in line
        and shlex.split(line)[shlex.split(line).index('-c') + 1].endswith('/purple_webp_paste_mac.mm')))
include = []
if case.get('shim'):
    shim = case['shim']
    header = (sources / shim['header']).read_text()
    assert header.count(shim['replace'][0]) == 1, shim['header']
    (work / 'shim' / shim['header']).parent.mkdir(parents=True, exist_ok=True)
    (work / 'shim' / shim['header']).write_text(shim['prefix'] + header.replace(*shim['replace']))
    include = ['-I' + str(work / 'shim'), *include]

if case['program'].endswith('.mm'):
    # The cases may touch only a pasteboard of their own: the program creates
    # one with a unique name, and runs under a QCoreApplication, for which the
    # production reader returns before it reaches the general pasteboard.
    program = (sources / 'purple/tests' / case['program']).read_text()
    assert 'generalPasteboard' not in program and 'pasteboardWithUniqueName' in program, case['program']
    assert 'QCoreApplication(' in program and 'QGuiApplication(' not in program and 'QApplication(' not in program, case['program']
    reader = (sources / 'purple/purple_webp_paste_mac.mm').read_text()
    guard = reader[reader.index('ReadMacMarkedWebpPaste('):]
    assert guard.index('qobject_cast<QGuiApplication*>') < guard.index('generalPasteboard'), 'purple_webp_paste_mac.mm'
pieces = slices(sources) if any(unit.startswith('slice:') for unit in case['units']) else {}
for name in case.get('generated', []):
    generate = {
        'voice-queue-bridge.inc': voice_queue_include,
        'customize-keymap.inc': customize_keymap_include,
        'playlists-service.inc': playlists_service_include,
        'playlist-player-queue.inc': playlist_player_queue_include,
        'music-listening-tracker.inc': music_listening_include,
        'music-song-file.inc': music_song_file_include,
        'recording-bin.inc': recording_bin_include,
        'sync-auto-service.inc': sync_auto_service_include,
        'sync-pickup.inc': sync_pickup_include,
        'sync-first-use-boundary.inc': sync_first_use_boundary_include,
        'sync-setup-status.inc': sync_setup_status_include,
        'sync-settings-link.inc': sync_settings_link_include,
        'recording-store-startup.inc': recording_startup_include,
        'recording-round-encoder.inc': recording_encoder_include,
    }.get(name, flow_include)
    (work / name).write_text(generate(sources))
    include.append('-I' + str(work))
units = []
for unit in [*case['units'], 'purple/tests/' + case['program']]:
    if unit == CORE:
        units += sorted((repo / 'Telegram/ThirdParty/purple_core/purple').glob('*.cpp'))
    elif unit.startswith('core:'):
        units.append(repo / 'Telegram/ThirdParty/purple_core' / unit[5:])
    elif unit.startswith('slice:'):
        units.append(work / (unit[6:] + '.cpp'))
        units[-1].write_text(pieces[unit[6:]])
    else:
        units.append(sources / unit)
objects = []
with (work / 'build.log').open('w') as log:
    for unit in case.get('syntax_units', []):
        command = [recipe[0], *include, *flags['.cpp'], '-fsyntax-only', str(sources / unit),
            '-MD', '-MF', str(work / (Path(unit).stem + '-syntax.d'))]
        subprocess.run(command, cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
    for source in units:
        objects.append(work / (source.stem + '.o'))
        toml = ['-I' + str(repo / 'Telegram/ThirdParty/purple_core/tomlplusplus')] if 'purple_core' in source.parts or case.get('toml') else []
        command = [recipe[0], *include, *toml, *flags.get(source.suffix, flags['.cpp']), '-g0',
            '-c', str(source), '-o', str(objects[-1]), '-MD', '-MF', str(objects[-1].with_suffix('.d'))]
        subprocess.run(command, cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
    link = [recipe[0]]
    for flag in ['-arch', '-isysroot']:
        if flag in recipe:
            link += [flag, recipe[recipe.index(flag) + 1]]
    for value in recipe:
        if value.startswith('-F'):
            link += [value, '-Wl,-rpath,' + value[2:]]
    binary = work / Path(case['program']).stem
    found = []
    if case.get('build_libraries'):
        manifest = (build / 'build.ninja').read_text(errors='replace')
        for name in case['build_libraries']:
            optional, name = name.startswith('?'), name.lstrip('?')
            names = {name, name[:-2] + '.dylib'} if name.endswith('.a') else {name}
            # CMake may name a Homebrew library with its version: libfoo.1.2.dylib.
            hits = sorted({value for value in manifest.split()
                    if re.sub(r'(\.\d+)+\.dylib$', '.dylib', Path(value).name) in names},
                key=lambda value: (not value.endswith('/' + name), value))
            assert hits or optional, 'no ' + name + ' in build.ninja'
            found += hits[:1]
    link += ['-Wl,-dead_strip', *map(str, objects), *[str(build / name) for name in case.get('objects', []) + case.get('libraries', [])], *found,
        *[value for name in case['frameworks'] for value in ('-framework', name)], *case.get('link', []), '-o', str(binary)]
    subprocess.run(link, cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
    if any('{fixtures}' in value for value in case.get('arguments', [])):
        (work / 'fixtures').mkdir(exist_ok=True)
        (work / 'fixture.cpp').write_text(FIXTURE)
        subprocess.run([recipe[0], *flags['.cpp'], '-g0', '-c', str(work / 'fixture.cpp'), '-o', str(work / 'fixture.o')],
            cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
        subprocess.run([*link[:link.index('-Wl,-dead_strip')], str(work / 'fixture.o'), '-framework', 'QtCore', '-framework', 'QtGui',
            '-o', str(work / 'fixture')], cwd=build, stdout=log, stderr=subprocess.STDOUT, check=True)
        subprocess.run([str(work / 'fixture'), str(work / 'fixtures/emoji.webp'), str(work / 'fixtures/emoji.png')],
            cwd=work, env=dict(os.environ, QT_QPA_PLATFORM='offscreen'), stdout=log, stderr=subprocess.STDOUT, check=True)
(work / 'inputs.json').write_text(json.dumps({'case': args.case, 'link': link,
    'syntaxSources': {unit: hashlib.sha256((sources / unit).read_bytes()).hexdigest() for unit in case.get('syntax_units', [])},
    'sources': {str(path.relative_to(repo) if repo in path.parents else path.relative_to(work)): hashlib.sha256(path.read_bytes()).hexdigest() for path in units}}, indent=2) + '\n')
arguments = [value.replace('{fixtures}', str(work / 'fixtures')) for value in case.get('arguments', [])]
result = subprocess.run([str(binary), *arguments], cwd=work, env=dict(os.environ, QT_QPA_PLATFORM='offscreen'))
print(args.case + ': exit ' + str(result.returncode))
sys.exit(result.returncode)
