/* pomera - run the DM250's stock editor, taken from this machine's own internal
 * memory by pomera-stock-setup, on the Debian text console.
 *
 *   pomera [FILE]     Alt+Esc saves the state and returns
 *
 * Installed setuid root, executable by group video only. Rules this file keeps:
 *  - whatever lies in a place the user can write (home, the tmpfs trees made for the
 *    editor) is touched with the user's own effective ids, never as root;
 *  - a user's directory is bound into the editor's tree through a descriptor that was
 *    opened as the user and found to belong to the user, never by name. The one
 *    exception is the folder of FILE: opened as the user too, but it may belong to
 *    someone else (/tmp), and the editor can do no more there than the user can;
 *  - once the editor runs, this process keeps the user's ids until the console is
 *    given back.
 * The chroot gives the old program the paths it expects; it is not a sandbox. The
 * editor has the rights of the user who started it, no more. The eMMC's device node
 * is not reachable because an ordinary user may not open it.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <drm/drm_fourcc.h>

#define W 1024
#define H 600
#define NFB 3
#define LIB "/usr/lib/pomera-stock"
#define INTERNAL "/mnt/pomera-internal"
#define BACKLIGHT "/sys/class/backlight/backlight"
#define BATTERY "/sys/class/power_supply/BATTERY"

static char R[512], HOME_[360];
static uid_t U;
static gid_t G;
static mode_t user_mask;
static int ja;
static volatile sig_atomic_t quit;
#define SAY(j, e) say(ja ? j : e)

static int say(const char *m) { fprintf(stderr, "pomera: %s\n", m); return 1; }
static void die(const char *w) { fprintf(stderr, "pomera: %s: %s\n", w, strerror(errno)); exit(1); }

/* ---- whose rights ------------------------------------------------------------- */
static void as_user(void) { if (setegid(G) || seteuid(U)) die("seteuid"); umask(user_mask); }
static void as_root(void) { if (seteuid(0) || setegid(0)) die("seteuid"); umask(022); }
/* in a child: the user for good */
static void be_user(void) { if (seteuid(0) || setgid(G) || setuid(U)) _exit(126); umask(user_mask); }
static int run_user(char *const argv[])
{
	int s = -1; pid_t p = fork();
	if (!p) { be_user(); execv(argv[0], argv); _exit(127); }
	if (p > 0) while (waitpid(p, &s, 0) < 0 && errno == EINTR) ;
	return s;
}

/* ---- small files --------------------------------------------------------------- */
static const char *P(const char *s) { static char b[4][1100]; static int i; i = (i + 1) & 3; snprintf(b[i], 1100, "%s%s", R, s); return b[i]; }
static void mkp(const char *p, mode_t mode)
{
	char b[1200]; snprintf(b, sizeof b, "%s", p);
	for (char *c = b + 1;; c++) if (*c == '/' || !*c) { char k = *c; *c = 0; mkdir(b, k ? 0755 : mode); *c = k; if (!k) break; }
}
static int put(const char *p, const char *v)
{
	int f = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644), r = -1;
	if (f >= 0) { size_t n = strlen(v); r = write(f, v, n) == (ssize_t)n ? 0 : -1; if (close(f)) r = -1; }
	return r;
}
static int gets_(const char *p, char *b, int n)
{
	int f = open(p, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC), r = f < 0 ? -1 : (int)read(f, b, n - 1);
	b[r > 0 ? r : 0] = 0; if (f >= 0) close(f);
	return r;
}
static int geti(const char *p, int d) { char b[32]; return gets_(p, b, 32) > 0 ? atoi(b) : d; }
/* a -> b, all or nothing */
static void cpfile(const char *a, const char *b)
{
	char t[900], k[8192]; ssize_t n; snprintf(t, sizeof t, "%s.new", b);
	int f = open(a, O_RDONLY | O_NOFOLLOW | O_CLOEXEC), bad = 0;
	if (f < 0) return;
	int g = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (g < 0) { close(f); return; }
	while ((n = read(f, k, sizeof k)) > 0) if (write(g, k, n) != n) bad = 1;
	if (n < 0) bad = 1;
	close(f); if (close(g)) bad = 1;
	if (bad || rename(t, b)) unlink(t);
}
static int hasbom(const char *p)
{
	unsigned char b[3] = {0}; int f = open(p, O_RDONLY | O_CLOEXEC), n = f < 0 ? 0 : (int)read(f, b, 3);
	if (f >= 0) close(f);
	return n == 3 && b[0] == 0xef && b[1] == 0xbb && b[2] == 0xbf;
}
/* The editor writes a byte order mark: a file that had none gets it taken off again. */
static void unbom(const char *p)
{
	struct stat z; char q[1400], k[65536]; ssize_t n; int bad = 0;
	if (!hasbom(p) || stat(p, &z) || !S_ISREG(z.st_mode) || z.st_nlink != 1 || z.st_uid != U) return;
	snprintf(q, sizeof q, "%s.XXXXXX", p);
	int f = open(p, O_RDONLY | O_CLOEXEC); if (f < 0) return;
	int g = mkostemp(q, O_CLOEXEC); if (g < 0) { close(f); return; }
	if (lseek(f, 3, SEEK_SET) != 3) bad = 1;
	while (!bad && (n = read(f, k, sizeof k)) != 0) if (n < 0 || write(g, k, n) != n) bad = 1;
	if (fchmod(g, z.st_mode & 0777) || fsync(g)) bad = 1;
	close(f); if (close(g)) bad = 1;
	if (bad || rename(q, p)) unlink(q);
}

/* ---- directories of the user ------------------------------------------------------ */
/* Opened with the user's rights and owned by the user, or the end. */
static int userdir(const char *p)
{
	struct stat z; as_user();
	int f = open(p, O_PATH | O_DIRECTORY | O_CLOEXEC);
	if (f < 0 || fstat(f, &z)) die(p);
	if (z.st_uid != U) { errno = EPERM; die(p); }
	as_root(); return f;
}
/* Binds what the descriptor stands for; never more than its own mount allows. */
static void bindfd(int f, const char *to, int ro)
{
	char s[40]; struct statvfs v; unsigned long fl = MS_NOSUID | MS_NODEV | MS_NOEXEC | (ro ? MS_RDONLY : 0);
	if (fstatvfs(f, &v)) die(to);
	if (v.f_flag & ST_RDONLY) fl |= MS_RDONLY;
	snprintf(s, sizeof s, "/proc/self/fd/%d", f);
	if (mount(s, to, 0, MS_BIND, 0) || mount(0, to, 0, MS_BIND | MS_REMOUNT | fl, 0)) die(to);
}
static void tmpfs(const char *at, int own)
{
	char o[64]; snprintf(o, 64, "mode=755,uid=%u,gid=%u", own ? U : 0, own ? G : 0);
	if (mount("tmpfs", P(at), "tmpfs", MS_NOSUID | MS_NODEV, o)) die(at);
}

/* ---- the /sys the editor expects: written as the user -------------------------------- */
static void sysput(const char *rel, const char *v)
{
	char b[1200]; snprintf(b, sizeof b, "%s/sys/%s", R, rel);
	char *s = strrchr(b, '/'); *s = 0; mkp(b, 0755); *s = '/'; put(b, v);
}
static void battery(void)
{
	char b[48], s[32];
	snprintf(b, sizeof b, "%d\n", geti(BATTERY "/capacity", 50)); sysput("class/power_supply/battery/capacity", b);
	sysput("class/power_supply/battery/status", gets_(BATTERY "/status", s, 32) > 0 ? s : "Discharging\n");
	snprintf(b, sizeof b, "%d\n", geti(BATTERY "/voltage_now", 3900000)); sysput("class/power_supply/battery/voltage_now", b);
}

/* ---- the console: always given back ------------------------------------------------- */
static struct { int on, drm, kb, tty, bl, mode, bright, blmax, seen, pipe, body[3]; uint32_t con; struct drm_mode_crtc old; } C = { .drm = -1, .kb = -1, .tty = -1, .bl = -1, .seen = -1, .pipe = -1 };
static uint32_t cursor_plane, blend; static uint64_t blend_old;
static void setblend(uint64_t v) { struct drm_mode_obj_set_property q = {.value = v, .prop_id = blend, .obj_id = cursor_plane, .obj_type = DRM_MODE_OBJECT_PLANE}; if (blend) ioctl(C.drm, DRM_IOCTL_MODE_OBJ_SETPROPERTY, &q); }
static void bright(int v) { char b[16]; int n = snprintf(b, 16, "%d", v); if (C.bl >= 0 && pwrite(C.bl, b, n, 0) < 0) {} }
static void backlight(void)
{
	int v = geti(P("/sys/class/backlight/rk28_bl/brightness"), -1);
	if (v > 0 && v != C.seen) { C.seen = v; bright(v > C.blmax ? C.blmax : v); }
}
static void giveback(void)
{
	if (!C.on) return;
	C.on = 0; if (seteuid(0)) {}
	C.old.set_connectors_ptr = (uintptr_t)&C.con; C.old.count_connectors = 1;
	ioctl(C.drm, DRM_IOCTL_MODE_SETCRTC, &C.old);
	if (cursor_plane) { struct drm_mode_set_plane sp = {.plane_id = cursor_plane}; ioctl(C.drm, DRM_IOCTL_MODE_SETPLANE, &sp); setblend(blend_old); }
	bright(C.bright);
	if (C.tty >= 0) ioctl(C.tty, KDSETMODE, C.mode);
	ioctl(C.kb, EVIOCGRAB, 0); ioctl(C.drm, DRM_IOCTL_DROP_MASTER, 0);
	if (C.pipe >= 0 && write(C.pipe, "", 1) < 0) {}
}
/* This process can be killed by the user (its real id is the user's). A helper that
 * cannot be waits for that, and then makes the text console readable again. */
static void guard(void)
{
	int p[2]; if (pipe2(p, O_CLOEXEC)) die("pipe");
	pid_t g = fork(); if (g < 0) die("fork");
	if (!g) {
		char b; if (setresuid(0, 0, 0)) _exit(1);
		setsid(); for (int i = 1; i < 32; i++) signal(i, SIG_IGN);
		for (int f = 0; f < 256; f++) if (f != p[0] && f != C.tty && f != C.bl) close(f);
		if (read(p[0], &b, 1) != 1) { usleep(300000); if (C.tty >= 0) ioctl(C.tty, KDSETMODE, C.mode); bright(C.bright); }
		_exit(0);
	}
	close(p[0]); C.pipe = p[1];
}
static void onsig(int s) { (void)s; quit = 1; }
/* Two planes let the VOP put the text cursor over the page: the shim then composes nothing.
 * Leaves env empty when this kernel cannot do it, and the shim goes on with its own copy. */
static uint32_t dumb(int w, int h, int vh, int bpp, uint32_t fmt, uint32_t *fb, uint64_t *off)
{
	struct drm_mode_create_dumb cd = {.width = w, .height = h, .bpp = bpp}; if (ioctl(C.drm, DRM_IOCTL_MODE_CREATE_DUMB, &cd) || cd.pitch != (uint32_t)w * bpp / 8) return 0;
	struct drm_mode_fb_cmd2 f2 = {.width = w, .height = vh, .pixel_format = fmt, .handles = {cd.handle}, .pitches = {cd.pitch}}; if (ioctl(C.drm, DRM_IOCTL_MODE_ADDFB2, &f2)) { struct drm_mode_destroy_dumb dd = {.handle = cd.handle}; ioctl(C.drm, DRM_IOCTL_MODE_DESTROY_DUMB, &dd); return 0; }
	struct drm_mode_map_dumb md = {.handle = cd.handle}; if (ioctl(C.drm, DRM_IOCTL_MODE_MAP_DUMB, &md)) return 0;
	*fb = f2.fb_id; *off = md.offset; return cd.handle;
}
static void planes(char *env, size_t n)
{
	static const char *const want[10] = {"FB_ID", "CRTC_ID", "SRC_X", "SRC_Y", "SRC_W", "SRC_H", "CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H"};
	struct drm_set_client_cap cap = {DRM_CLIENT_CAP_ATOMIC, 1}; uint32_t id[8] = {0}, pl[2] = {0}, prop[10] = {0}, fb[6] = {0}, hd[6] = {0}; int fd[3] = {-1, -1, -1}; uint64_t off[6], coverage = 0;
	struct drm_mode_get_plane_res pr = {.plane_id_ptr = (uintptr_t)id, .count_planes = 8};
	*env = 0; if (ioctl(C.drm, DRM_IOCTL_SET_CLIENT_CAP, &cap) || ioctl(C.drm, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)) return;
	for (uint32_t i = 0; i < pr.count_planes && i < 8; i++) {
		uint32_t p[64]; uint64_t v[64]; struct drm_mode_obj_get_properties g = {.props_ptr = (uintptr_t)p, .prop_values_ptr = (uintptr_t)v, .count_props = 64, .obj_id = id[i], .obj_type = DRM_MODE_OBJECT_PLANE};
		if (ioctl(C.drm, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &g)) return;
		for (uint32_t k = 0; k < g.count_props && k < 64; k++) {
			struct drm_mode_get_property q = {.prop_id = p[k]}; if (ioctl(C.drm, DRM_IOCTL_MODE_GETPROPERTY, &q)) return;
			if (!strcmp(q.name, "type")) { if (v[k] == 1) pl[0] = id[i]; else if (!pl[1]) pl[1] = id[i]; }
			for (int j = 0; j < 10; j++) if (!strcmp(q.name, want[j])) prop[j] = p[k];
			/* A kernel that lets one choose: colours that are not multiplied by alpha. Without the property the VOP does just that. */
			if (id[i] == pl[1] && !strcmp(q.name, "pixel blend mode")) {
				struct drm_mode_property_enum e[8]; struct drm_mode_get_property w = {.prop_id = p[k], .enum_blob_ptr = (uintptr_t)e, .count_enum_blobs = 8};
				if (!ioctl(C.drm, DRM_IOCTL_MODE_GETPROPERTY, &w)) for (uint32_t j = 0; j < w.count_enum_blobs && j < 8; j++) { if (!strcmp(e[j].name, "Coverage")) { blend = p[k]; coverage = e[j].value; } else if (!strcmp(e[j].name, "Pre-multiplied")) blend_old = e[j].value; }          /* the standard value is given back, not what a killed run may have left */
			}
		}
	}
	if (!pl[0] || !pl[1]) return;
	for (int j = 0; j < 10; j++) if (!prop[j]) return;
	for (int i = 0; i < 6; i++) {          /* two for the editor, which maps them in double height, one spare, three cursors */
		uint32_t h = i < 3 ? dumb(W, H * 2, H, 16, DRM_FORMAT_RGB565, fb + i, off + i) : dumb(64, 64, 64, 32, DRM_FORMAT_ARGB8888, fb + i, off + i); hd[i] = h;
		if (h && i < 3) { struct drm_prime_handle ph = {.handle = h, .flags = DRM_CLOEXEC | DRM_RDWR}; if (ioctl(C.drm, DRM_IOCTL_PRIME_HANDLE_TO_FD, &ph)) h = 0; else fd[i] = ph.fd; }
		if (h) continue;
		for (int j = 0; j < 6; j++) {          /* not enough memory: nothing is kept */
			if (j < 3 && fd[j] >= 0) close(fd[j]);
			if (fb[j]) ioctl(C.drm, DRM_IOCTL_MODE_RMFB, fb + j);
			struct drm_mode_destroy_dumb dd = {.handle = hd[j]}; if (hd[j]) ioctl(C.drm, DRM_IOCTL_MODE_DESTROY_DUMB, &dd);
		}
		blend = 0; return;
	}
	int k = snprintf(env, n, "POMERA_PLANES=%u %d %u %d %u %d", fb[0], fd[0], fb[1], fd[1], fb[2], fd[2]);
	for (int i = 3; i < 6; i++) k += snprintf(env + k, n - k, " %u %llu", fb[i], (unsigned long long)off[i]);
	k += snprintf(env + k, n - k, " %u %u", pl[0], pl[1]); for (int j = 0; j < 10; j++) k += snprintf(env + k, n - k, " %u", prop[j]);
	for (int i = 0; i < 3; i++) C.body[i] = fd[i]; cursor_plane = pl[1]; setblend(coverage);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

/* ---- pomera FILE ------------------------------------------------------------------- */
static struct { int on, isnew, bom, resume; char path[1300], dir[1024], name[256], ext[8]; } F;
static int file_arg(const char *arg)
{
	char q[1024], *real = 0; struct stat z;
	if (strlen(arg) > 1000) return SAY("名前が長すぎます", "name too long");
	for (const char *s = arg; *s; s++) if ((unsigned char)*s < 32 || *s == 127) return SAY("名前に使えない文字があります", "control characters in the name");
	snprintf(q, sizeof q, "%s", arg); char *sl = strrchr(q, '/'); const char *bn = sl ? sl + 1 : q;
	if (!stat(arg, &z)) {
		if (!S_ISREG(z.st_mode)) return SAY("文書ではないので開けません", "not a regular file");
		if (access(arg, R_OK) || !(real = realpath(arg, 0))) die(arg);
		if (z.st_size > 1500000) return SAY("大きすぎて開けません（1.5MB まで）", "too large (1.5 MB at most)");
	} else {
		if (errno != ENOENT) die(arg);
		if (sl) *sl = 0;
		char *d = realpath(sl ? (*q ? q : "/") : ".", 0); if (!d) die(arg);
		if (asprintf(&real, "%s/%s", strcmp(d, "/") ? d : "", bn) < 0) die(arg);
		free(d); F.isnew = 1;
	}
	for (const char *s = real; *s; s++) if ((unsigned char)*s < 32) return SAY("名前に使えない文字があります", "control characters in the name");
	char *b = strrchr(real, '/'), *e = strrchr(b, '.');
	if (!e || e == b + 1 || !e[1] || strlen(e + 1) > 3 || e - b - 1 > 144 || b - real > 1000)
		return SAY("拡張子が 1〜3 文字の文書（.txt・.md など）だけを開けます", "only documents with an extension of 1 to 3 letters (.txt, .md)");
	snprintf(F.path, sizeof F.path, "%s", real); snprintf(F.ext, sizeof F.ext, "%s", e + 1); *e = 0;
	snprintf(F.name, sizeof F.name, "%s", b + 1); *b = 0; snprintf(F.dir, sizeof F.dir, "%s", *real ? real : "/");
	free(real); F.bom = !F.isnew && hasbom(F.path); F.on = 1;
	return 0;
}
/* "path" next to the kept state: the document it belongs to, and what it looked like then */
static void mark_line(char *b, size_t n)
{
	struct stat z; memset(&z, 0, sizeof z); if (stat(F.path, &z)) {}
	snprintf(b, n, "%s\n%lld.%09ld %lld\n", F.path, (long long)z.st_mtim.tv_sec, (long)z.st_mtim.tv_nsec, (long long)z.st_size);
}
static const char *const HIBE[] = {"hibe.bin", "hibe0.bin", "hibe1.bin", "path", 0};
/* Unsaved changes of the last document are kept in SYS. 0 go on, else the exit code. */
static int file_state(const char *st, const char *sys)
{
	char m[800], had[1400], is[1400], a[800], b[800]; snprintf(m, sizeof m, "%s/path", sys);
	int marked = gets_(m, had, sizeof had) > 0, left = 0; struct stat y;
	for (int i = 0; i < 3; i++) { snprintf(b, sizeof b, "%s/%s", sys, HIBE[i]); if (!lstat(b, &y) && y.st_size) left = 1; }
	if (!marked && left) snprintf(had, sizeof had, ja ? "前回の文書" : "the last document");          /* the last run ended badly: whose text it is, is not known */
	if (marked || left) {
		mark_line(is, sizeof is);
		if (!strcmp(had, is)) { F.resume = 1; return 0; }
		char *nl = strchr(had, '\n'); if (nl) *nl = 0;
		if (marked && strcmp(had, F.path) && !stat(had, &y) && S_ISREG(y.st_mode)) {
			fprintf(stderr, ja ? "pomera: 「%s」に保存していない変更が残っています。\n先に pomera でその文書を開き、保存してください。\n"
			                   : "pomera: unsaved changes are waiting in %s: open it and save it first\n", had);
			return 4;
		}
		/* that document is gone, or was changed by something else: put the old state aside, never away */
		snprintf(a, sizeof a, "%s/kept-%lld", st, (long long)time(0));
		if (rename(sys, a)) die(a);
		mkp(sys, 0700);
		fprintf(stderr, ja ? "pomera: 「%s」の保存していない変更を %s に移しました（文書が無いか、ほかで変更されたか、前回の終了が正常でなかったためです）\n"
		                   : "pomera: unsaved changes of %s were moved to %s (it is gone, was changed elsewhere, or the last run ended badly)\n", had, a);
	}
	for (int i = 0; HIBE[i]; i++) { snprintf(b, sizeof b, "%s/%s", sys, HIBE[i]); unlink(b); }
	for (int i = 0; i < 2; i++) { const char *n = i ? "ver.bin" : "sys.bin"; snprintf(a, sizeof a, "%s/sys/%s", st, n); snprintf(b, sizeof b, "%s/%s", sys, n); cpfile(a, b); }
	return 0;
}

int main(int c, char **v)
{
	/* ---- a clean start, whatever the caller left ---- */
	int dbg = getuid() == 0; static char lf[600];
	const char *su = dbg ? getenv("SUDO_UID") : 0, *base = dbg ? getenv("POMERA_ROOT") : 0, *lang = getenv("LANG");
	if (dbg && getenv("POMERA_LOG")) snprintf(lf, sizeof lf, "%s", getenv("POMERA_LOG"));
	U = su ? (uid_t)atoi(su) : getuid(); ja = lang && !strncmp(lang, "ja", 2);
	snprintf(R, sizeof R, "%s", base ? base : "/var/lib/pomera-stock/root");
	clearenv(); setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1); setenv("LC_ALL", "C.UTF-8", 1); user_mask = umask(022);
	for (int f = 0; f < 3; f++) if (fcntl(f, F_GETFD) < 0 && open("/dev/null", O_RDWR) != f) return 1;
	for (int f = 3; f < 1024; f++) close(f);
	sigset_t none; sigemptyset(&none); sigprocmask(SIG_SETMASK, &none, 0); signal(SIGCHLD, SIG_DFL);

	int opts = 1; if (c > 1 && !strcmp(v[1], "--")) { v++; c--; opts = 0; }
	if (c > 2 || (c == 2 && opts && v[1][0] == '-')) {
		int ok = c == 2 && !strcmp(v[1], "--help");
		fprintf(ok ? stdout : stderr, ja ? "使い方: pomera [文書]\nポメラの純正エディタを開きます。Alt+Esc で保存して戻ります。\n文書は ~/Documents/Pomera/ に入ります。\n"
		                                 : "usage: pomera [FILE]\nOpens the Pomera's own editor. Alt+Esc saves the state and returns.\nDocuments are in ~/Documents/Pomera/.\n");
		return ok ? 0 : 2;
	}
	if (geteuid()) return SAY("権限の設定が正しくありません（パッケージを入れ直してください）", "not installed setuid root");
	if (!U) return SAY("普段の利用者で実行してください（sudo は不要です）", "run it as a normal user, without sudo");
	struct passwd *pw = getpwuid(U); if (!pw) die("user");
	G = pw->pw_gid;
	if (pw->pw_dir[0] != '/' || strlen(pw->pw_dir) >= sizeof HOME_) return SAY("ホームの場所が使えません", "unusable home directory");
	snprintf(HOME_, sizeof HOME_, "%s", pw->pw_dir);
	int lock = open(P("/.complete"), O_RDONLY | O_CLOEXEC);
	if (lock < 0) return SAY("最初に 1 回だけ、sudo pomera-stock-setup を実行してください", "run this once first: sudo pomera-stock-setup");
	if (flock(lock, LOCK_SH | LOCK_NB)) return SAY("セットアップの実行中です", "the setup is running");
	if (dbg && initgroups(pw->pw_name, G)) die("initgroups");          /* else: the groups the user came with */

	/* The person must be the one logged in on the console that is showing. */
	struct vt_stat vs; struct stat z; char t[1500]; int tty = open("/dev/tty0", O_RDWR | O_CLOEXEC | O_NOCTTY);
	if (!dbg) {
		if (tty < 0 || ioctl(tty, VT_GETSTATE, &vs)) die("/dev/tty0");
		snprintf(t, sizeof t, "/dev/tty%d", vs.v_active);
		if (stat(t, &z) || z.st_uid != U) return SAY("本体の画面でログインしてから、その画面で実行してください", "log in on the machine's own console and run it there");
	}
	if (c == 2) { as_user(); if (file_arg(v[1])) return 1; as_root(); }

	/* ---- the screen: refuse early when a desktop owns it ---- */
	int d = C.drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC); if (d < 0) die("/dev/dri/card0");
	if (ioctl(d, DRM_IOCTL_SET_MASTER, 0)) return SAY("ほかのプログラム（デスクトップなど）が画面を使っています。文字だけの画面で実行してください", "another program (a desktop?) owns the screen; run it from the text console");
	uint32_t cr[4] = {0}, co[4] = {0}, en[4];
	struct drm_mode_card_res rs = {.crtc_id_ptr = (uintptr_t)cr, .connector_id_ptr = (uintptr_t)co, .encoder_id_ptr = (uintptr_t)en, .count_crtcs = 4, .count_connectors = 4, .count_encoders = 4};
	if (ioctl(d, DRM_IOCTL_MODE_GETRESOURCES, &rs)) die("GETRESOURCES");
	C.con = co[0]; C.old.crtc_id = cr[0];
	if (ioctl(d, DRM_IOCTL_MODE_GETCRTC, &C.old) || !C.old.mode_valid || C.old.mode.hdisplay != W || C.old.mode.vdisplay != H) return SAY("液晶が 1024x600 で点いていません", "the panel is not on in 1024x600");
	struct { uint32_t id; uint64_t off; } fb[NFB];
	for (int i = 0; i < NFB; i++) {
		struct drm_mode_create_dumb cd = {.width = W, .height = H, .bpp = 16}; if (ioctl(d, DRM_IOCTL_MODE_CREATE_DUMB, &cd)) die("CREATE_DUMB");
		if (cd.pitch != W * 2) return SAY("画面の形が想定と違います", "unexpected pitch");
		struct drm_mode_fb_cmd2 f2 = {.width = W, .height = H, .pixel_format = DRM_FORMAT_RGB565, .handles = {cd.handle}, .pitches = {cd.pitch}}; if (ioctl(d, DRM_IOCTL_MODE_ADDFB2, &f2)) die("ADDFB2");
		struct drm_mode_map_dumb md = {.handle = cd.handle}; if (ioctl(d, DRM_IOCTL_MODE_MAP_DUMB, &md)) die("MAP_DUMB");
		fb[i].id = f2.fb_id; fb[i].off = md.offset;
	}

	/* ---- the user's directories and state, as the user ---- */
	char doc[600], memo[600], st[600], sys[700];
	snprintf(doc, sizeof doc, "%s/Documents/Pomera", HOME_); snprintf(memo, sizeof memo, "%s/Documents/Pomera_memo", HOME_);
	snprintf(st, sizeof st, "%s/.local/share/pomera-stock", HOME_); snprintf(sys, sizeof sys, "%s/%s", st, F.on ? "sys_file" : "sys");
	static const char *const sd[] = {"sys", "user_dic", "sys2", "sys_info", "sync_dir", 0};
	int internal; { struct stat a, b; internal = !stat(INTERNAL, &a) && !stat("/mnt", &b) && a.st_dev != b.st_dev; }
	as_user();
	mkp(doc, 0755); mkp(memo, 0755); mkp(st, 0700); if (chmod(st, 0700)) die(st);
	for (int i = 0; sd[i]; i++) { snprintf(t, sizeof t, "%s/%s", st, sd[i]); mkp(t, 0700); }
	if (F.on) { mkp(sys, 0700); int r = file_state(st, sys); if (r) return r; }
	if (internal) {
		snprintf(t, sizeof t, "%s/内蔵メモリ", doc); if (lstat(t, &z) && symlink(INTERNAL "/Pomera", t)) {}
		snprintf(t, sizeof t, "%s/内蔵メモリの日記", doc); if (lstat(t, &z) && symlink(INTERNAL "/Pomera_memo", t)) {}
	}
	snprintf(t, sizeof t, "%s/sys_info/brightlevel.dat", st); if (lstat(t, &z)) cpfile(P("/brightlevel.dat"), t);
	snprintf(t, sizeof t, "%s/user_dic/.justsystems", st); int seed = lstat(t, &z) && !stat(P("/user_dic_seed/.justsystems"), &z);
	as_root();
	/* these two finish before anything is mounted: they are ordinary processes of the user */
	if (seed) { char to[700]; snprintf(to, sizeof to, "%s/user_dic/", st); run_user((char *[]){"/bin/cp", "-r", "--", (char *)P("/user_dic_seed/.justsystems"), to, 0}); }
	if (internal && !stat(INTERNAL "/Pomera_memo", &z)) { char mb[700]; snprintf(mb, sizeof mb, "%s/memo_base", st); run_user((char *[]){"/usr/bin/python3", "-I", LIB "/memo_import.py", INTERNAL "/Pomera_memo", memo, mb, 0}); }

	/* ---- the editor's tree, in a mount namespace of its own ---- */
	if (unshare(CLONE_NEWNS) || mount(0, "/", 0, MS_REC | MS_PRIVATE, 0)) die("unshare");
	int sfd[5], dfd = userdir(doc), mfd = userdir(memo), ofd = -1;
	for (int i = 0; sd[i]; i++) { snprintf(t, sizeof t, "%s/%s", st, sd[i]); sfd[i] = userdir(i ? t : sys); }
	int indoc = F.on && !strcmp(F.dir, doc);
	if (F.on && !indoc) { as_user(); ofd = open(F.dir, O_PATH | O_DIRECTORY | O_CLOEXEC); if (ofd < 0) die(F.dir); as_root(); }
	if (mount(R, R, 0, MS_BIND, 0) || mount(LIB "/shim.so", P("/shim.so"), 0, MS_BIND, 0) || mount(0, R, 0, MS_BIND | MS_REMOUNT | MS_NOSUID | MS_NODEV | MS_RDONLY, 0)) die("bind root");
	tmpfs("/dev", 0); tmpfs("/home/public", 0); tmpfs("/mnt", 0); tmpfs("/media", 0); tmpfs("/sys", 1); tmpfs("/tmp", 1);
	if (mount("proc", P("/proc"), "proc", MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0)) die("proc");
	static const char *const nd[] = {"/dev/null", "/dev/zero", "/dev/urandom", 0};
	for (int i = 0; nd[i]; i++) if (put(P(nd[i]), "") || mount(nd[i], P(nd[i]), 0, MS_BIND, 0)) die(nd[i]);
	if (mkdir(P("/dev/shm"), 01777) || chmod(P("/dev/shm"), 01777)) die("/dev/shm");
	/* the editor only looks whether these exist; they are empty files */
	static const int pn[] = {6, 7, 8, 9, 10, 11, 12, 23, 25, 26};
	for (unsigned i = 0; i < sizeof pn / sizeof *pn; i++) { snprintf(t, 64, "/dev/mmcblk0p%d", pn[i]); put(P(t), ""); }
	for (int i = 0; sd[i]; i++) { snprintf(t, 64, "/home/%s", sd[i]); bindfd(sfd[i], P(t), 0); close(sfd[i]); }
	if (mkdir(P("/home/public/Pomera"), 0755) || mkdir(P("/home/public/Pomera_memo"), 0755) || mkdir(P("/home/public/open"), 0755)) die("/home/public");
	bindfd(dfd, P("/home/public/Pomera"), 0); bindfd(mfd, P("/home/public/Pomera_memo"), 0); if (ofd >= 0) { bindfd(ofd, P("/home/public/open"), 0); close(ofd); }
	close(dfd); close(mfd);
	/* the internal memory at the same path as outside, read-only: the links in the documents folder work on both sides */
	if (internal) { int f = open(INTERNAL, O_PATH | O_DIRECTORY | O_CLOEXEC); if (f >= 0 && !mkdir(P(INTERNAL), 0755)) bindfd(f, P(INTERNAL), 1); if (f >= 0) close(f); }

	C.blmax = geti(BACKLIGHT "/max_brightness", 255); C.bright = geti(BACKLIGHT "/brightness", 128); C.bl = open(BACKLIGHT "/brightness", O_WRONLY | O_CLOEXEC);
	as_user();
	snprintf(t, 32, "%d", C.bright); sysput("class/backlight/rk28_bl/brightness", t);
	static const char *const sy[] = {"class/gpio/export", "", "class/gpio/unexport", "", "class/power_supply/battery/health", "Good\n", "class/net/wlan0/address", "00:00:00:00:00:00", "class/bluetooth/hci0/address", "00:00:00:00:00:00",
		"devices/20072000.i2c/i2c-0/0-0045/tc3589x-keypad/startup_key", "", "devices/system/cpu/cpu0/cpufreq/scaling_max_freq", "", "devices/system/cpu/cpu0/cpufreq/scaling_min_freq", "", 0};
	for (int i = 0; sy[i]; i += 2) sysput(sy[i], sy[i + 1]);
	static const int gp[] = {8, 20, 39, 40, 44};
	for (int i = 0; i < 5; i++) { snprintf(t, 64, "class/gpio/gpio%d/direction", gp[i]); sysput(t, "in"); snprintf(t, 64, "class/gpio/gpio%d/value", gp[i]); sysput(t, "1\n"); }
	battery();
	if (mkfifo(P("/tmp/ev0"), 0600) || mkfifo(P("/tmp/ev1"), 0600)) die("fifo");
	int e0 = open(P("/tmp/ev0"), O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC); if (e0 < 0) die("fifo");
	as_root();

	/* ---- the keyboard: keyd's output if there is one, else the matrix; Alt and the right Shift are on gpio-keys ---- */
	int kb = -1, gk = -1, kd = -1; DIR *D = opendir("/dev/input"); struct dirent *de; if (!D) die("/dev/input");
	while ((de = readdir(D))) {
		char n[80] = ""; if (strncmp(de->d_name, "event", 5)) continue;
		snprintf(t, sizeof t, "/dev/input/%s", de->d_name); int f = open(t, O_RDONLY | O_NONBLOCK | O_CLOEXEC); if (f < 0) continue;
		ioctl(f, EVIOCGNAME(79), n);
		if (kd < 0 && !strcmp(n, "keyd virtual keyboard")) kd = f; else if (kb < 0 && !strcmp(n, "tc3589x-keypad")) kb = f; else if (gk < 0 && !strcmp(n, "gpio-keys")) gk = f; else close(f);
	}
	closedir(D);
	if (kd >= 0) { if (kb >= 0) close(kb); kb = kd; }
	if (kb < 0) return SAY("キーボードが見つかりません", "no keyboard");
	for (int i = 0; i < 100; i++) {          /* the Enter that started us is still down */
		unsigned char k[KEY_MAX / 8 + 1] = {0}; int any = 0; ioctl(kb, EVIOCGKEY(sizeof k), k);
		for (unsigned j = 0; j < sizeof k; j++) any |= k[j];
		if (!any) break;
		usleep(10000);
	}
	/* a new document is made now that nothing above can refuse any more */
	if (F.on && F.isnew) { as_user(); int f = open(F.path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0666); if (f < 0) die(F.path); close(f); as_root(); }

	/* ---- from here on the console is ours, and giveback() runs whatever happens ---- */
	C.kb = kb; C.tty = tty; C.mode = KD_TEXT; if (tty >= 0) ioctl(tty, KDGETMODE, &C.mode);
	/* fbterm paints the console itself: leave the mode alone, or the text below comes back over it */
	{ struct vt_mode vm; if (tty >= 0 && !ioctl(tty, VT_GETMODE, &vm) && vm.mode == VT_PROCESS) C.tty = -1; }
	guard(); atexit(giveback);
	struct sigaction sa = {.sa_handler = onsig}, ig = {.sa_handler = SIG_IGN};
	static const int sq[] = {SIGTERM, SIGINT, SIGHUP, SIGQUIT, 0}, si[] = {SIGTSTP, SIGTTIN, SIGTTOU, SIGPIPE, SIGALRM, SIGVTALRM, SIGPROF, SIGUSR1, SIGUSR2, SIGXCPU, SIGXFSZ, 0};
	for (int i = 0; sq[i]; i++) sigaction(sq[i], &sa, 0);
	for (int i = 0; si[i]; i++) sigaction(si[i], &ig, 0);
	C.on = 1;
	if (ioctl(kb, EVIOCGRAB, 1)) die("EVIOCGRAB");
	{ struct input_event x; while (read(kb, &x, sizeof x) > 0) ; while (gk >= 0 && read(gk, &x, sizeof x) > 0) ; }
	if (C.tty >= 0) ioctl(C.tty, KDSETMODE, KD_GRAPHICS);
	{ struct drm_mode_crtc m = C.old; m.set_connectors_ptr = (uintptr_t)&C.con; m.count_connectors = 1; m.fb_id = fb[0].id; m.x = m.y = 0; if (ioctl(d, DRM_IOCTL_MODE_SETCRTC, &m)) die("SETCRTC"); }

	char kms[256], pln[400], openv[1500] = ""; planes(pln, sizeof pln);
	int n = snprintf(kms, sizeof kms, "POMERA_KMS=%d %u", d, cr[0]); for (int i = 0; i < NFB; i++) n += snprintf(kms + n, sizeof kms - n, " %u %llu", fb[i].id, (unsigned long long)fb[i].off);
	if (F.on && !F.resume) snprintf(openv, sizeof openv, "POMERA_OPEN=%s\n%s\n%s", indoc ? "Pomera" : "open", F.name, F.ext);
	pid_t me = getpid(), pid = fork(); if (pid < 0) die("fork");
	if (!pid) {
		C.on = 0; for (int i = 1; i < 32; i++) signal(i, SIG_DFL);
		int lg = *lf ? open(lf, O_WRONLY | O_CREAT | O_TRUNC, 0644) : open("/dev/null", O_WRONLY), in = open("/dev/null", O_RDONLY);
		if (dup2(in, 0) < 0 || dup2(lg, 1) < 0 || dup2(lg, 2) < 0) _exit(126);
		setpgid(0, 0); struct rlimit rl = {0, 0}; setrlimit(RLIMIT_CORE, &rl);
		for (int f = 3; f < 256; f++) if (f != d && !(*pln && (f == C.body[0] || f == C.body[1] || f == C.body[2]))) close(f);
		fcntl(d, F_SETFD, 0); if (*pln) for (int i = 0; i < 3; i++) fcntl(C.body[i], F_SETFD, 0);
		if (chdir(R) || chroot(R) || chdir("/")) _exit(126);
		be_user();
		if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != me) _exit(126);
		char *env[] = {"LD_PRELOAD=/lib/libdl.so.2:/shim.so", "LANG=ja_JP.UTF-8", "TZ=Asia/Tokyo", "HOME=/home/user_dic", "PATH=/bin:/sbin:/usr/bin:/usr/sbin", kms, *pln ? pln : "NOPLANES=1", *openv ? openv : (char *)0, 0};
		execve("/FactoryMode.RELEASE", (char *[]){"/FactoryMode.RELEASE", 0}, env); _exit(127);
	}
	as_user();          /* root is over until giveback() */

	/* the keys the stock keyboard has; any other would be an error to the editor */
	static const unsigned char ok[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54,
		56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 85, 89, 92, 93, 94, 97, 103, 105, 106, 108, 110, 111, 124, 139};
	unsigned char allow[KEY_CNT] = {0}; for (unsigned i = 0; i < sizeof ok; i++) allow[ok[i]] = 1;
	int alt = 0, status = 0, asked = 0; double tb = now(), tq = 0;
	for (;;) {
		struct pollfd pf[2] = {{kb, POLLIN, 0}, {gk, POLLIN, 0}}; poll(pf, 2, 200);
		for (int i = 0; i < 2; i++) {
			struct input_event x; int f = i ? gk : kb; if (f < 0) continue;
			while (read(f, &x, sizeof x) == (ssize_t)sizeof x) {
				int k = x.code; if (x.type != EV_KEY) continue;
				if (i && k != KEY_LEFTALT && k != KEY_RIGHTSHIFT) continue;          /* power and lid stay with Debian */
				if (k == KEY_LEFTALT) alt = x.value != 0;
				if (k == KEY_ESC && alt) { if (x.value == 1) quit = 1; continue; }
				if (k == KEY_GRAVE) k = KEY_ZENKAKUHANKAKU;
				if (k == KEY_LEFTMETA) k = KEY_MENU;
				if (asked || k >= KEY_CNT || !allow[k]) continue;
				x.code = k; struct input_event o[2] = {x, {.type = EV_SYN}}; if (write(e0, o, sizeof o) < 0) {}
			}
			if (pf[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { if (i) gk = -1; else { kb = -1; quit = 1; } }          /* the keyboard went away: save and leave */
		}
		if (quit && !asked) { asked = 1; tq = now(); kill(pid, SIGTERM); }
		if (asked && now() - tq > 25) kill(pid, SIGKILL);
		backlight(); if (now() - tb >= 20) { tb = now(); battery(); }
		pid_t w = waitpid(pid, &status, WNOHANG); if (w == pid || (w < 0 && errno == ECHILD)) break;
	}
	int fine = WIFEXITED(status) && !WEXITSTATUS(status), clean = fine && !access(P("/tmp/clean"), F_OK);
	giveback(); as_user();

	/* ---- the document and its state, as the user ---- */
	if (F.on) {
		if (!F.bom) unbom(F.path);
		if (clean) for (int i = 0; HIBE[i]; i++) { snprintf(t, sizeof t, "%s/%s", sys, HIBE[i]); unlink(t); }
		else if (fine) { char m[1400]; mark_line(m, sizeof m); snprintf(t, sizeof t, "%s/path", sys); char q[1510]; snprintf(q, sizeof q, "%s.new", t); if (put(q, m) || rename(q, t)) unlink(q); }
		if (clean && F.isnew && !stat(F.path, &z) && !z.st_size) unlink(F.path);
		if (fine) for (int i = 0; i < 2; i++) { char a[800], b[800]; const char *q = i ? "ver.bin" : "sys.bin"; snprintf(a, sizeof a, "%s/%s", sys, q); snprintf(b, sizeof b, "%s/sys/%s", st, q); cpfile(a, b); }
	}
	/* write the kept state out, without making anyone wait for a slow card */
	if (!fork()) {
		be_user(); setsid(); for (int f = 0; f < 1024; f++) close(f);          /* nothing root opened stays with it */
		static const char *const w[] = {"hibe.bin", "hibe0.bin", "hibe1.bin", "sys.bin", "path", 0};
		for (int i = 0; w[i]; i++) { snprintf(t, sizeof t, "%s/%s", sys, w[i]); int f = open(t, O_RDONLY | O_NOFOLLOW | O_NONBLOCK); if (f >= 0) { fsync(f); close(f); } }
		_exit(0);
	}
	if (F.on && fine && !clean) SAY("保存していない変更があります。同じ文書をもう一度開くと、続きから書けます", "unsaved changes are kept: open the same document again to go on");
	if (WIFSIGNALED(status)) { fprintf(stderr, "pomera: the editor was stopped by signal %d\n", WTERMSIG(status)); return 1; }
	if (WEXITSTATUS(status)) { fprintf(stderr, "pomera: the editor ended with code %d\n", WEXITSTATUS(status)); return 1; }
	return F.on && !clean ? 3 : 0;
}
