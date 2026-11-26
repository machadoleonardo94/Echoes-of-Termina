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
