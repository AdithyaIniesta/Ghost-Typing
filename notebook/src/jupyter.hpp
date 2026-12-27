#pragma once
#include <filesystem>

// True while a Jupyter on this PC runs cells of the notebook, or did a moment
// ago. Jupyter writes results into the file a second after the last one; if the
// file is changed before that, they are lost.
bool jupyter_is_working_on(const std::filesystem::path& notebook);
