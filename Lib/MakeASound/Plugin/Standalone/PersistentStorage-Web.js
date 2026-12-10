// The standalone's settings outlive a reload: the app support root, eacp's
// appDataDirectory() under Emscripten's HOME, is an IndexedDB file system, read
// back before main() and written after each save (flushPersistentStorage).
// Nothing under node, which has no IndexedDB and runs the tests on its own disk.
(function () {
    if (typeof indexedDB == 'undefined')
        return;

    var root = '/home/web_user/.local/share';
    var syncing = false;
    var again = false;

    // One write at a time; a save during one is written once it is done.
    Module['makeAsoundSyncStorage'] = function () {
        if (syncing) {
            again = true;
            return;
        }

        syncing = true;

        FS.syncfs(false, function (error) {
            syncing = false;

            if (error)
                console.warn('MakeASound: could not store the settings', error);

            if (again) {
                again = false;
                Module['makeAsoundSyncStorage']();
            }
        });
    };

    Module['preRun'] = [].concat(Module['preRun'] || []);
    Module['preRun'].push(function () {
        FS.mkdirTree(root);
        FS.mount(IDBFS, {}, root);
        addRunDependency('makeasound-storage');

        FS.syncfs(true, function (error) {
            if (error)
                console.warn('MakeASound: could not read the settings', error);

            removeRunDependency('makeasound-storage');
        });
    });
})();
