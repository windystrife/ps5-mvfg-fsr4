# The PS Patch System's key for an entry of its xml_prospero file, re-done independently in Python from its source
# (illusionyy/ps-patch-system: shared/stringid.h stringid_l, FNV-1a over a char that is signed on the console;
# patch-server/patch_web_xml.cpp calc_hash). Its !_settings.xml marks an entry switched on by this key ("%08x").
# Prints the values native/one/tests/user_patches_test.c (test_psp_padding) expects:
#   python3 native/one/tests/psp_key.py


def sid(s):
    h = 0x811C9DC5
    for b in s.encode("utf-8"):
        c = b - 256 if b >= 128 else b
        h = (0x01000193 * (h ^ (c & 0xFFFFFFFF))) & 0xFFFFFFFF
    return h


def key(name, title="", elf="", ver="01.002.001"):
    return sid("xml_prospero") ^ sid("PPSA38500.xml") ^ sid(name) ^ sid(title) ^ sid(elf) ^ sid(ver)


if __name__ == "__main__":
    for args in [
        ("Weather",),
        ("Straddles the code end",),
        ("Base zero",),
        ("Café & view", "GTA VI", "", "mask"),
    ]:
        print("%08x" % key(*args), args)
