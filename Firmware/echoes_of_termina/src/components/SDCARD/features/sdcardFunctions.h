#if !defined(SDCARD_FEATURES)
#define SDCARD_FEATURES

#include "shared/dependencies.h"

void listDir(fs::FS &fs, const char *dirname, uint8_t levels)
{
  LOG("Listing directory: %s\n", dirname);

  File root = fs.open(dirname);
  if (!root)
  {
    LOG("%s\n", "Failed to open directory");
    return;
  }
  if (!root.isDirectory())
  {
    LOG("%s\n", "Not a directory");
    return;
  }

  File file = root.openNextFile();
  while (file)
  {
    if (file.isDirectory())
    {
      LOG("  DIR : %s\n", file.name());
      if (levels)
      {
        listDir(fs, file.name(), levels - 1);
      }
    }
    else
    {
      LOG("  FILE: %s  SIZE: %u\n", file.name(), (unsigned)file.size());
    }
    file = root.openNextFile();
  }
}

void createDir(fs::FS &fs, const char *path)
{
  LOG("Creating Dir: %s\n", path);
  if (fs.mkdir(path))
  {
    LOG("%s\n", "Dir created");
  }
  else
  {
    LOG("%s\n", "mkdir failed");
  }
}

// An upload writes "<name>.part" and renames it to the real name only after the
// last byte has landed (services/wifi_portal.h), so a .part on the card is by
// definition a transfer that never finished: a brownout, a phone that went away,
// or a reset. Nothing reads one, and the media paths only ever see the renamed
// file. They are therefore garbage the next time the board comes up, and this is
// where they are dropped - no NVS flag, no bookkeeping: the filename is the
// record, and the size in the log says how far the transfer got.
//
// Collected first, deleted after each directory is closed: a delete during
// openNextFile() iteration can skip an entry in FATFS. Four is enough for a card
// that has been through one interruption; anything beyond it waits for the next
// boot and is counted in the log rather than silently ignored.
#define PARTIAL_SWEEP_MAX 4
#define PARTIAL_PATH_MAX 160
static char _partial_paths[PARTIAL_SWEEP_MAX][PARTIAL_PATH_MAX];
static uint32_t _partial_sizes[PARTIAL_SWEEP_MAX];
static uint8_t _partial_count;
static uint16_t _partial_overflow;

static void collectPartials(fs::FS &fs, const char *dirname, uint8_t depth)
{
  File dir = fs.open(dirname);
  if (!dir || !dir.isDirectory())
    return;

  for (File f = dir.openNextFile(); f;)
  {
    const String path = String(f.path());
    if (f.isDirectory())
    {
      if (depth > 1)
        collectPartials(fs, path.c_str(), depth - 1);
    }
    else if (path.endsWith(".part"))
    {
      if (_partial_count < PARTIAL_SWEEP_MAX)
      {
        strncpy(_partial_paths[_partial_count], path.c_str(), PARTIAL_PATH_MAX - 1);
        _partial_paths[_partial_count][PARTIAL_PATH_MAX - 1] = '\0';
        _partial_sizes[_partial_count] = f.size();
        _partial_count++;
      }
      else
      {
        _partial_overflow++;
      }
    }
    f = dir.openNextFile();
  }
  dir.close();
}

// Remove unfinished uploads left under /Echoes. Returns how many went.
uint8_t removePartialUploads(fs::FS &fs)
{
  _partial_count = 0;
  _partial_overflow = 0;
  collectPartials(fs, "/Echoes", 3);

  uint8_t removed = 0;
  for (uint8_t i = 0; i < _partial_count; i++)
  {
    if (fs.remove(_partial_paths[i]))
    {
      // A reset never closes the file, and FAT commits the directory entry's size
      // only on close: a brownout therefore leaves the .part listed at 0 B even
      // though 10 MB went into it. The serial progress lines are the record of how
      // far the transfer got; printing "0 KB" here would only mislead.
      const uint32_t kb = _partial_sizes[i] / 1024;
      if (kb)
        LOG("[SD CARD] Removed unfinished upload: %s (%u KB)\n", _partial_paths[i], (unsigned)kb);
      else
        LOG("[SD CARD] Removed unfinished upload: %s\n", _partial_paths[i]);
      removed++;
    }
    else
    {
      LOG("[SD CARD] Could not remove unfinished upload: %s\n", _partial_paths[i]);
    }
  }
  if (_partial_overflow)
    LOG("[SD CARD] %u more unfinished upload(s) left for the next boot\n",
        (unsigned)_partial_overflow);
  return removed;
}

void removeDir(fs::FS &fs, const char *path)
{
  LOG("Removing Dir: %s\n", path);
  if (fs.rmdir(path))
  {
    LOG("%s\n", "Dir removed");
  }
  else
  {
    LOG("%s\n", "rmdir failed");
  }
}

void readFile(fs::FS &fs, const char *path)
{
  LOG("Reading file: %s\n", path);

  File file = fs.open(path);
  if (!file)
  {
    LOG("%s\n", "Failed to open file for reading");
    return;
  }

  // Header stamped, contents raw: the file body is data, not a log line.
  LOG("Read from file (%s):\n", path);
  while (file.available())
  {
    log_raw("%c", (char)file.read());
  }
  file.close();
}

void writeFile(fs::FS &fs, const char *path, const char *message)
{
  LOG("Writing file: %s\n", path);

  File file = fs.open(path, FILE_WRITE);
  if (!file)
  {
    LOG("%s\n", "Failed to open file for writing");
    return;
  }
  if (file.print(message))
  {
    LOG("%s\n", "File written");
  }
  else
  {
    LOG("%s\n", "Write failed");
  }
  file.close();
}

void appendFile(fs::FS &fs, const char *path, const char *message)
{
  LOG("Appending to file: %s\n", path);

  File file = fs.open(path, FILE_APPEND);
  if (!file)
  {
    LOG("%s\n", "Failed to open file for appending");
    return;
  }
  if (file.print(message))
  {
    LOG("%s\n", "Message appended");
  }
  else
  {
    LOG("%s\n", "Append failed");
  }
  file.close();
}

void renameFile(fs::FS &fs, const char *path1, const char *path2)
{
  LOG("Renaming file %s to %s\n", path1, path2);
  if (fs.rename(path1, path2))
  {
    LOG("%s\n", "File renamed");
  }
  else
  {
    LOG("%s\n", "Rename failed");
  }
}

void deleteFile(fs::FS &fs, const char *path)
{
  LOG("Deleting file: %s\n", path);
  if (fs.remove(path))
  {
    LOG("%s\n", "File deleted");
  }
  else
  {
    LOG("%s\n", "Delete failed");
  }
}

void testFileIO(fs::FS &fs, const char *path)
{
  File file = fs.open(path);
  static uint8_t buf[512];
  size_t len = 0;
  uint32_t start = millis();
  uint32_t end = start;
  if (file)
  {
    len = file.size();
    size_t flen = len;
    start = millis();
    while (len)
    {
      size_t toRead = len;
      if (toRead > 512)
      {
        toRead = 512;
      }
      file.read(buf, toRead);
      len -= toRead;
    }
    end = millis() - start;
    LOG("%u bytes read for %u ms\n", flen, end);
    file.close();
  }
  else
  {
    LOG("%s\n", "Failed to open file for reading");
  }

  file = fs.open(path, FILE_WRITE);
  if (!file)
  {
    LOG("%s\n", "Failed to open file for writing");
    return;
  }

  size_t i;
  start = millis();
  for (i = 0; i < 2048; i++)
  {
    file.write(buf, 512);
  }
  end = millis() - start;
  LOG("%u bytes written for %u ms\n", 2048 * 512, end);
  file.close();
}

#endif // SDCARD_FEATURES
