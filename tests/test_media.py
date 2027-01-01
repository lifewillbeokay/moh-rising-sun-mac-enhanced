"""Test the same Metal kernel Enhanced binds, without game content."""

from tests.native_fixture import MetalFixture, case, requires_metal


@requires_metal
class MediaTests(MetalFixture):
    source = "media.mm"

    test_bicubic_pixels_and_resource_reuse = case()
