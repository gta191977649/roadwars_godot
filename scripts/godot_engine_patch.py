"""Apply the narrowly scoped reflection-atlas lifetime fix to the pinned engine."""
import hashlib
import subprocess
from pathlib import Path

RELATIVE_PATH = "servers/rendering/renderer_rd/storage_rd/light_storage.cpp"
ANCHOR = "void LightStorage::_reflection_atlas_clear(ReflectionAtlas *p_reflection_atlas) {\n"
CLEANUP = """	// The six shared face views depend on the cube color texture.
	// Freeing the parent also retires those dependent views and framebuffers.
	if (p_reflection_atlas->color_buffer.is_valid()) {
		RD::get_singleton()->free_rid(p_reflection_atlas->color_buffer);
		p_reflection_atlas->color_buffer = RID();
	}
	for (int face = 0; face < 6; face++) {
		p_reflection_atlas->color_views[face] = RID();
		p_reflection_atlas->color_fbs[face] = RID();
	}

"""


def patch_digest():
    return hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


def apply_patch(source):
    original = subprocess.check_output(
        ["git", "show", "HEAD:" + RELATIVE_PATH], cwd=source).decode("utf-8")
    if original.count(ANCHOR) != 1:
        raise ValueError("Reflection atlas cleanup anchor changed")
    patched = original.replace(ANCHOR, ANCHOR + CLEANUP)
    changed = subprocess.check_output(
        ["git", "diff", "--name-only", "HEAD"], cwd=source, text=True).splitlines()
    if any(path != RELATIVE_PATH for path in changed):
        raise ValueError("Engine source contains changes outside the approved lifetime patch")
    target = source / RELATIVE_PATH
    current = target.read_text(encoding="utf-8")
    if current not in (original, patched):
        raise ValueError("Preserving unexpected local changes in engine light storage")
    if current != patched:
        target.write_text(patched, encoding="utf-8", newline="\n")
