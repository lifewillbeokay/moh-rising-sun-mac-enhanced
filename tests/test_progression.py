"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

from tests.native_fixture import NativeFixture, case


class ProgressionTests(NativeFixture):
    source = "progression.cpp"

    test_message_registration_and_queue_word_layout = case("queue-layout")
    test_distinct_deaths_late_gate_and_relock = case("gates")
    test_consumed_player_checkpoint_only = case("escort")
    test_tank_obstructions_and_track_animation = case("contact")
    test_kitchen_restore_rotation_interaction_and_locks = case("doors")
    test_confirmed_hit_on_either_interrogator_uses_one_timer_and_doorway_event = case("interrogation")
    test_rooftop_hits_interrupt_only_the_rooftop_pair = case("rooftop")
    test_interrogation_requires_live_solo_player_impact_and_waiting_scene = case("interrogation-guards")
    test_cook_handoff_queue_drain_partial_cleanup_and_reload = case("fire")
    test_translated_continuations = NativeFixture.check_module
    test_dispatch_and_session_guards = case("guards")
