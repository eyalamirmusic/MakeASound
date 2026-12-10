// The JS half of PersistentStorage-Web.cpp: writes the IndexedDB file system
// PersistentStorage-Web.pre.js mounted back to IndexedDB. Nothing under node,
// where nothing is mounted.

addToLibrary({
  $MakeASoundStorage__deps: ['$FS'],
  $MakeASoundStorage: {
    syncing: false,
    again: false,

    // One write at a time; a save during one is written once it is done.
    sync() {
      if (MakeASoundStorage.syncing) {
        MakeASoundStorage.again = true;
        return;
      }

      MakeASoundStorage.syncing = true;

      FS.syncfs(false, (error) => {
        MakeASoundStorage.syncing = false;

        if (error)
          console.warn('MakeASound: could not store the settings', error);

        if (MakeASoundStorage.again) {
          MakeASoundStorage.again = false;
          MakeASoundStorage.sync();
        }
      });
    },
  },

  makeasound_sync_storage__deps: ['$MakeASoundStorage'],
  makeasound_sync_storage: () => {
    if (typeof indexedDB != 'undefined')
      MakeASoundStorage.sync();
  },
});
