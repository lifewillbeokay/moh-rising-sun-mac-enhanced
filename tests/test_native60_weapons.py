"""Exercise weapon timing in synthetic guest memory and optional local US game module."""

from tests.native_fixture import NativeFixture, case


class Native60WeaponTests(NativeFixture):
    source = "native60_weapons.cpp"
    module_flags = ("-O2",)

    test_automatic_mount_reload_and_guards = case()
    test_translated_cadence_recoil_and_damage = NativeFixture.check_module
