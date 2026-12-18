# Welcome

The first-sign-in setup for FreeBSD-X: a few pages to make the desktop yours.

1. **Hello**: your name, and your keyboard layout.
2. **Wi-Fi**: choose a network (or nothing, with a cable or none).
3. **Look**: light or dark, an accent colour, a wallpaper of yours.
4. **Your picture**: one of the built-in ones, one of yours, or none.
5. **Privacy**: location, camera and microphone, each on or off.
6. **Taskbar**: the weather button, what's pinned, and the Quick Settings tiles.
7. **Done**: a few shortcuts worth knowing.

Every page can be skipped, and so can all of it. Everything is set through the
same services Settings uses, so all of it can be changed there later; nothing is
sent anywhere. The desktop opens it once, after a person's first sign-in, and
never again; Settings > System > "Run the welcome again" opens it whenever.

Part of **FreeBSD-X**, a GUI platform for FreeBSD. The full workspace is a
multi-repo project assembled with the [`repo`](https://gerrit.googlesource.com/git-repo)
tool:

```sh
repo init -u https://github.com/freebsd-x/manifest.git
repo sync
```

## License

Released under the MIT License — see [LICENSE](LICENSE).
