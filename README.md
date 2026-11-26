The Fast Lines Of Code Counter (flocc)
======================================

The Fast Lines Of Code Counter (flocc) is a tool which quickly traverses
a directory tree and counts the lines of code, comments and blank lines
of known source files.

The directory traversed can be on a file system or it can be a git-tree
object, referenced by a git revision. In git mode the revision does not
need to be checked out to a working tree.

As output is provides a summary of the numbers counted and numbers for
each programming or markup language found in the source tree. The output
can also be saved to a JSON file, which will contain very detailed
statistics for every file and directory.

To run the tool, just do

	$ cd ~/your/source/tree
	$ flocc .

For git mode, do:

	$ cd ~/your/source/tree
	$ flocc --git v1.0	# v1.0 would be a git-tag

The tool is in its early stages, but already useful. Please report any
bugs or feature requests to <joro@8bytes.org>.

Have a lot of fun!

Counting runs in a thread pool sized to the hardware concurrency reported
by the system (falling back to one worker). Use `-j N` or `--jobs N` to set
the number of workers, for example `flocc -j 4 src`. Traversal, Git object
lookup, and result accounting remain on the main thread.

Run `make check` for the pool, filesystem, and Git regression checks.

The summary uses blue column headings and totals, with magenta language
names, on color-capable terminals. Colors and bold text use the terminal's
terminfo capabilities. Redirected or piped output, terminals without color
support, and unset or unknown `TERM` values produce plain text. Set a
nonempty `NO_COLOR` environment variable to disable colors.

Human-readable counts and timing figures use commas to separate groups of
three digits. JSON output keeps unformatted numeric values.

Building requires the libgit2 and terminfo development libraries (the latter
is commonly provided by the ncurses development package and linked as
`-ltinfo`).

Summary mode classifies unknown files but skips reading their contents;
only supported files participate in summary duplicate detection. Detailed
JSON continues to include unknown files and their duplicate relationships.
