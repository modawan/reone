# ControllerImage

[ControllerImage](https://github.com/icculus/ControllerImage) draws the buttons of the controller in use. `extern/controllerimage` is a squashed git subtree of part of its repository: the library, the tool that packs its art, the licenses, and of the standard art the pictures for Xbox 360, Xbox One, PlayStation 3 to 5, Switch and Steam Deck controllers. A controller without art of its own gets the Xbox 360's pictures.

## Updating ControllerImage

An update needs a commit that holds just those files, made in a full clone of ControllerImage. The identity and date are fixed so that the same commit always gives the same import:

```
make_import() (
    export GIT_INDEX_FILE=$(mktemp -u)
    art=art/standard/gamepad
    git ls-tree -r "$1" -- LICENSE.txt DATA-LICENSE.txt \
        src/controllerimage.c src/controllerimage.h src/make-controllerimage-data.c \
        src/nanosvg.h src/nanosvgrast.h art/standard/credits.txt \
        $art/xbox360 $art/xboxone $art/ps3 $art/ps4 $art/ps5 \
        $art/joyconpair $art/switchpro $art/steamdeck | git update-index --index-info
    tree=$(git write-tree)
    rm -f "$GIT_INDEX_FILE"
    date=$(git log -1 --format=%cI "$1")
    git branch -f "import-$1" "$(
        GIT_AUTHOR_NAME=controllerimage GIT_AUTHOR_EMAIL=controllerimage GIT_AUTHOR_DATE=$date \
        GIT_COMMITTER_NAME=controllerimage GIT_COMMITTER_EMAIL=controllerimage GIT_COMMITTER_DATE=$date \
        git commit-tree "$tree" -m "ControllerImage $1: the files reone uses")"
)
make_import 0460d85     # the commit in extern/controllerimage, which the pull compares with
make_import <new commit>
```

Then, in reone:

```
git subtree pull --squash --prefix=extern/controllerimage <path to the ControllerImage clone> import-<new commit>
```

Update the commit named in `cmake/controllerimage/CMakeLists.txt` as well. To bring in another controller's art, make the first import with the list above, then add the folder to the list here and make the second with it.
