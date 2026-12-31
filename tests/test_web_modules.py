"""Keep browser updates from mixing cached storage and setlist module versions."""
import shutil
import subprocess
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]

class WebModuleTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_copy_saved_preset_effects(self):
        subprocess.run(['node',str(ROOT/'tests/js/preset_effect_copy.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_ten_parameter_addresses_and_storage(self):
        subprocess.run(['node',str(ROOT/'tests/js/ten_parameters.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)
    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_bluetooth_transport(self):
        subprocess.run(['node',str(ROOT/'tests/js/ble.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=30)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_drum_patterns(self):
        """drum patterns render to loops (Drums page, looper)"""
        subprocess.run(['node',str(ROOT/'tests/js/drum_patterns.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_midi_clock(self):
        """the external MIDI clock and the drums following it"""
        subprocess.run(['node',str(ROOT/'tests/js/midi_clock.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=120)

    def test_drums_files(self):
        """the user's own kits and MIDI rhythms"""
        subprocess.run(['node',str(ROOT/'tests/js/drums_files.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=120)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_drums_engine(self):
        """MX5 drum machine engine: patterns, kits, presets, synthesis and orders"""
        subprocess.run(['node',str(ROOT/'tests/js/drums.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=120)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_metronome(self):
        """metronome and loop scheduler"""
        subprocess.run(['node',str(ROOT/'tests/js/metronome.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_bluetooth_help(self):
        """the guide shown where the browser blocks Bluetooth"""
        subprocess.run(['node',str(ROOT/'tests/js/bluetooth_help.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_phone_keyboard(self):
        """the part of the page the phone's keyboard leaves"""
        subprocess.run(['node',str(ROOT/'tests/js/phone_keyboard.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_value_bubble(self):
        """the value floating over a knob turned by touch"""
        subprocess.run(['node',str(ROOT/'tests/js/value_bubble.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_tempo(self):
        """one global tempo"""
        subprocess.run(['node',str(ROOT/'tests/js/tempo.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_dsp_cost(self):
        """DSP load estimate"""
        subprocess.run(['node',str(ROOT/'tests/js/dsp_cost.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_effect_info(self):
        """every effect has a description and references, translated in every language"""
        subprocess.run(['node',str(ROOT/'tests/js/effect_info.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_telemetry(self):
        """opt-in anonymous usage counters and the stats page's reading"""
        subprocess.run(['node',str(ROOT/'tests/js/telemetry.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_bug_report(self):
        """Report a bug: versions, connection and browser in a pre-filled GitHub issue"""
        subprocess.run(['node',str(ROOT/'tests/js/bug_report.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_input_panel(self):
        """the chain's INPUT panel: INSTRUMENT GTR / BASS read from glb-0 and set with CC 45"""
        subprocess.run(['node',str(ROOT/'tests/js/input_panel.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_effect_usage(self):
        """effect usage counts kept in this browser"""
        subprocess.run(['node',str(ROOT/'tests/js/effect_usage.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_gain_filters(self):
        """gain filters"""
        subprocess.run(['node',str(ROOT/'tests/js/gain_filters.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_audio_input(self):
        """USB audio input"""
        subprocess.run(['node',str(ROOT/'tests/js/audio_input.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_tuner_pedal(self):
        """tuner pedal"""
        subprocess.run(['node',str(ROOT/'tests/js/tuner_pedal.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_usb_connect_opens_ports_and_names_a_busy_one(self):
        subprocess.run(['node',str(ROOT/'tests/js/usb_connect.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=30)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_selected_block_workbench(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_workbench.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_free_chain_insert_and_move(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_free_chain.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_split_join_names_and_levels(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_split_join.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_read_only_frost_detection(self):
        subprocess.run(['node',str(ROOT/'tests/js/onboarding.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_stock_firmware_connection_guidance(self):
        subprocess.run(['node',str(ROOT/'tests/js/connection_guidance.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_combined_model_library(self):
        subprocess.run(['node',str(ROOT/'tests/js/model_library.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_named_capture_selector(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_model.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_storage_write_recovery(self):
        subprocess.run(['node',str(ROOT/'tests/js/storage_retries.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_chocolate_controller_protocol(self):
        subprocess.run(['node',str(ROOT/'tests/js/chocolate.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_ir_blend(self):
        """two cabinet IRs blended offline: length, mix law, polarity, alignment, cuts, no clipping"""
        subprocess.run(['node',str(ROOT/'tests/js/ir_blend.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_auto_level(self):
        """cabinet loudness and suggested VOL; AMP models scaled to a common output level"""
        subprocess.run(['node',str(ROOT/'tests/js/level_match.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)
        subprocess.run(['node',str(ROOT/'tests/js/app_blend_level.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=120)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_tone3000(self):
        """TONE3000 picker: PKCE, authorize address, file choice, token on every call, localhost-only relay"""
        subprocess.run(['node',str(ROOT/'tests/js/tone3000.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_di_player(self):
        """DI riff player: loop region, position, play/pause/stop, volume and output"""
        subprocess.run(['node',str(ROOT/'tests/js/di_player.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_looper_engine(self):
        subprocess.run(['node',str(ROOT/'tests/js/looper.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_favorite_effects(self):
        subprocess.run(['node',str(ROOT/'tests/js/favorites.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_interface_language_tables(self):
        subprocess.run(['node',str(ROOT/'tests/js/i18n.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_versioned_module_graph_and_storage_contract(self):
        subprocess.run(['node',str(ROOT/'tests/js/web_modules.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_live_reorder_and_save_preset(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_order_save.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_live_effect_replacement_over_a_lossy_link(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_settype.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=60)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_color_pedals(self):
        subprocess.run(['node',str(ROOT/'tests/js/color_gear.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_stored_to_human_knob_units(self):
        subprocess.run(['node',str(ROOT/'tests/js/stored_units.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_demo_store_and_simulated_presets(self):
        subprocess.run(['node',str(ROOT/'tests/js/demo_store.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_live_undo_redo_history(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_history.mjs')],cwd=ROOT,check=True,capture_output=True,text=True)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_continuous_live_knob_edits(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_knob_queue.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=20)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_all_bass_switches_in_one_step(self):
        subprocess.run(['node',str(ROOT/'tests/js/live_all_bass.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=20)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_app_pedal_failure_paths(self):
        subprocess.run(['node',str(ROOT/'tests/js/app_pedal_faults.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=170)

    @unittest.skipUnless(shutil.which('node'),'Node.js needed')
    def test_single_upload_offers_a_free_number(self):
        subprocess.run(['node',str(ROOT/'tests/js/app_free_slot.mjs')],cwd=ROOT,check=True,capture_output=True,text=True,timeout=90)
