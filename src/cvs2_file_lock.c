/* The music library's open files, and the one processor they count on.
 *
 * A thread of the library goes through its table of files at a raised priority: nothing else of the game ran on the
 * console meanwhile, so the game's own calls (the close above all, which wipes an entry without any lock) never met it
 * half way. Here they did: the thread then opened a file without a name, the library gave up, and the game stood still
 * between two fights. So each of these calls is made with the processor to itself (win32_compat.c, xbox_HighEnter).
 * On Windows, where the threads have real priorities and it was never seen, the library's own lock does it (CMakeLists.txt).
 * The CMake files give the recompiled functions the names with _body; nothing the game computes changes. */
extern void xbox_HighEnter(void), xbox_HighLeave(void);
#define ALONE(f) extern void f##_body(void); void f(void) { xbox_HighEnter(); f##_body(); xbox_HighLeave(); }
ALONE(sub_002140E0)     /* the library's pass */
ALONE(sub_00213720)     /* open */
ALONE(sub_00214160)     /* close */
ALONE(sub_00213860)     /* seek */
ALONE(sub_00213920)     /* ask for a read */
ALONE(sub_00213DF0)     /* stop a read */
ALONE(sub_00213BC0)     /* set the sector size */
