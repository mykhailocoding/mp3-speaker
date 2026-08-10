//---------------------------------------------------------------------------------------------------------------------
// Main purpose of the program is to give the user the possibility to play the music. Esp32 is used to carry out the
// logic, sd card to store the mp3 tracks and i2s amplifier as well as speaker to play it. The program establishes
// connection with the sd card and finds all tracks in the specific folder. After that the i2s module is initialised
// and the menu appears in the terminal. The user is now able to play the music, turn up/down the volume, switch
// between tracks and pause them.
//
// Author: Mykhailo Aponchukov
//---------------------------------------------------------------------------------------------------------------------
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "esp_vfs_fat.h"       //sd card
#include "sdmmc_cmd.h"         //sd card
#include "driver/sdmmc_host.h" //sd card

#define MOUNT_POINT "/sdcard"
#define DIR_PATH "/tracks"     //folder with tracks

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"
#include <fcntl.h>             //making the standard input non-blocking
#include <dirent.h>            //for scanning sd card's directory

#include "driver/i2s_std.h"    //standard ESP-IDF I2S driver
#define MINIMP3_IMPLEMENTATION //needed to unlock the logic of the library
#include "minimp3.h"           //external library for the mp3 decoding

#define MP3_BUF_SIZE (16 * 1024)

//================================================================
// Pinout:
// sd card: 3V - 3.3V, GND - GND, CLK - 39, d0 - 40, CMD - 38
// I2S: VIN - 5v, GND - GND, SD - 3.3V, DIN - 6, BCLK - 5, LRC - 4
//================================================================

static i2s_chan_handle_t tx_handle = NULL;

typedef struct _Tracks_info_
{
  int total;
  int current_index;
  float volume;
  bool change_track;
  bool play;
} Tracks_info;

//---------------------------------------------------------------------------------------------------------------------
/// @brief Increases size of the array.
/// @param buffer array
/// @param buffer_size old buffer size
/// @return pointer to new increased array
char** increase_buffer(char** buffer, int* buffer_size)
{
  int new_buffer_size = *buffer_size + 5;//add another 5 places to the array
  char** temporal_buffer = realloc(buffer, new_buffer_size * sizeof(char*));
  if(!temporal_buffer)
  {
    return NULL;
  }
  buffer = temporal_buffer;
  *buffer_size = new_buffer_size;
  return buffer;
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Frees array of track names.
/// @param tracks array of track names
/// @param count number of track names in the array
void free_tracks(char** tracks, int count)
{
  if(!tracks)
  {
    printf("Tracks array is NULL");
    return;
  }
  for(int i = 0; i < count; i++)
  {
    free(*(tracks + i));
  }
  free(tracks);
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Finds all .mp3 files in the given directory. Writes their paths to the array of the strings. Counts the
/// total number of found tracks.
/// @param dir_path specified directory
/// @param track_count number of tracks
/// @return array of the strings(paths of the tracks)
char** find_all_tracks(const char* dir_path, int* track_count)
{
  int buffer_size = 5;//starting from the 5 tracks
  int number_tracks = 0;
  char** tracks = malloc(buffer_size * sizeof(char*));
  if(!tracks)
  {
    printf("Not enough memory!");
    return NULL;
  }

  DIR* dir = opendir(dir_path);
  if(!dir)
  {
    printf("Could not open the directory!");
    free(tracks);
    return NULL;
  }
  struct dirent* entry;
  while((entry = readdir(dir)) != NULL)
  {
    char* ext = strrchr(entry->d_name, '.');
    if(ext && strcasecmp(ext, ".mp3") == 0)
    {
      if(buffer_size <= number_tracks)//dynamically increase the array to match the tracks' number
      {
        char** tmp_tracks = increase_buffer(tracks, &buffer_size);
        if(!tmp_tracks)
        {
          closedir(dir);
          free_tracks(tracks, number_tracks);
          printf("Not enough memory!\n");
          return NULL;
        }
        tracks = tmp_tracks;
      }
      size_t path_legth  = strlen(dir_path) + 1 + strlen(entry->d_name) + 1;//+1 for '/' +1 for '\0'
      *(tracks + number_tracks) = malloc(path_legth * sizeof(char));
      if(!*(tracks + number_tracks))
      {
        printf("Not enough memory!\n");
        closedir(dir);
        free_tracks(tracks, number_tracks);
        return NULL;
      }
      snprintf(*(tracks + number_tracks), path_legth, "%s/%s", dir_path, entry->d_name);
      number_tracks++;
    }
  }
  printf("Found %d tracks in the %s directory\n", number_tracks, dir_path);
  closedir(dir);
  *track_count = number_tracks;
  return tracks;
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Returns the string(path) of the current track.
/// @param tracks_info struct with the information about tracks
/// @param tracks array of the paths of the tracks
/// @return string(path) of the current track
char* get_track_name(Tracks_info* tracks_info, char** tracks)
{
  return *(tracks + tracks_info->current_index);
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Prints the menu.
/// @param tracks_info struct with the information about tracks
/// @param tracks array of the paths of the tracks
void print_menu(Tracks_info* tracks_info, char** tracks)
{
  printf("\nCurrent track: %s\n", get_track_name(tracks_info, tracks));
  printf("Volume: %0.0f\n", tracks_info->volume * 100.0f);
  printf("Navigation: \n");
  printf("\u2191 - increase the volume\n");
  printf("\u2193 - decrease the volume\n");
  printf("\u2190 - previous song\n");
  printf("\u2192 - next song\n");
  printf("whitespace - pause\n");
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Checks and identifies the serial input.
void check_serial_input(Tracks_info* tracks_info, char** tracks)
{
  int c = getchar();
  if(c == EOF)
  {
    return;
  }
  if(c == ' ')//whitespace
  {
    tracks_info->play = !tracks_info->play;
  }
  if(c == '\033')
  {
    vTaskDelay(pdMS_TO_TICKS(10));//so the '[' and A/B/C etc. have enough time to arrive to the buffer
    if(getchar() == '[')
    {
      int key = getchar();
      if(key == 'A')//arrow up
      {
        tracks_info->volume +=0.05f;
        if(tracks_info->volume > 1.0f)
        {
          tracks_info->volume = 1.0f;
        }
        print_menu(tracks_info, tracks);
      }
      else  if(key == 'B')//arrow down
      {
        tracks_info->volume -= 0.05f;
        if(tracks_info->volume < 0.0f)
        {
          tracks_info->volume = 0.0f;
        }
        print_menu(tracks_info, tracks);
      }
      else  if(key == 'C')//arrow right
      {
        if(tracks_info->total > 0)
        {
          tracks_info->current_index = (tracks_info->current_index + 1) % tracks_info->total;
          tracks_info->change_track = true;
        }
      }
      else  if(key == 'D')//arrow left
      {
        if(tracks_info->total > 0)
        {
          tracks_info->current_index = (tracks_info->current_index - 1 + tracks_info->total) % tracks_info->total;
          tracks_info->change_track = true;
        }
      }
    }
  }
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Initialises i2s module.
void initialise_i2s()
{
  i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  i2s_new_channel(&chan_cfg, &tx_handle, NULL);

  i2s_std_config_t std_cfg = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = I2S_GPIO_UNUSED,
      .bclk = GPIO_NUM_5,
      .ws = GPIO_NUM_4,
      .dout = GPIO_NUM_6,
      .din = I2S_GPIO_UNUSED,
    },
  };

  i2s_channel_init_std_mode(tx_handle, &std_cfg);
  printf("Initialised i2s successfully!\n");
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Checks if the track has the id3 header at the beginning and skips it.
/// @param file file of the track
void skip_id3_header(FILE* file)
{
  uint8_t id3_header[10];//header is exactly 10 characters long
  if(fread(id3_header, 1, 10, file) != 10)
  {
    printf("Less than 10 characters in the file!\n");
    fseek(file, 0, SEEK_SET);
    return;
  }

  //if it is not a header we set the cursor back and exit the function
  if(id3_header[0] != 'I' || id3_header[1] != 'D' || id3_header[2] != '3')
  {
    printf("No header at the beginning!\n");
    fseek(file, 0, SEEK_SET);
    return;
  }

  //calculate the length of the metadata
  uint32_t tag_size = ((id3_header[6] & 0x7F) << 21) |
                      ((id3_header[7] & 0x7F) << 14) |
                      ((id3_header[8] & 0x7F) << 7)  |
                      (id3_header[9] & 0x7F);

  //skip the header and the metadata
  fseek(file, tag_size + 10, SEEK_SET);
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Identifies the number of free bytes in buffer. Writes new bytes from the mp3 file to the buffer.
/// @param file mp3 file
/// @param buffer buffer where the bytes are stored before being played
/// @param bytes_in_buffer bytes that are left in the buffer unplayed
void refill_input_buffer(FILE* file, uint8_t* buffer, size_t* bytes_in_buffer)
{
  //checking if there is a space in the buffer
  if(*bytes_in_buffer >= MP3_BUF_SIZE)
  {
    printf("No more place in the buffer!\n");
    return;
  }

  //calculate free bytes in the buffer
  size_t bytes_to_read = MP3_BUF_SIZE - *bytes_in_buffer;

  //append new bytes to the already existing
  size_t bytes_read = fread(buffer + *bytes_in_buffer, 1, bytes_to_read, file);
  *bytes_in_buffer += bytes_read;
  //printf("Successfully refilled the buffer!\n");//for debugging
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Shifts the unplayed bytes from the end of the buffer to the beginning.
/// @param buffer buffer where the bytes are stored before being played
/// @param bytes_in_buffer bytes that are left in the buffer unplayed
/// @param bytes_to_discard bytes that were played and need to be discarded
void shift_buffer(uint8_t* buffer, size_t* bytes_in_buffer, size_t bytes_to_discard)
{
  //check that we will not discard more bytes that there is in the buffer
  if(bytes_to_discard > *bytes_in_buffer)
  {
    printf("The amount of the bytes to discard was bigger than the bytes in buffer!\n");
    bytes_to_discard = *bytes_in_buffer;
  }

  //update the number of bytes in the buffer
  *bytes_in_buffer -= bytes_to_discard;
  //move the bytes that were not read yet to the begin of the buffer
  //(overwrite the ones that were read already)
  memmove(buffer, buffer + bytes_to_discard, *bytes_in_buffer);
  //printf("Bytes shifted successfully!\n");//for debugging
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Reconfigures the sample rate if the new is different.
/// @param new_sample_rate new sample rate
/// @param current_sample_rate previous sample rate
void reconfigure_i2s_clock(int new_sample_rate, int* current_sample_rate)
{
  if(new_sample_rate == *current_sample_rate)
  {
    //printf("The new sample rate is the same, no need to reconfigure!\n");//for debugging
    return;
  }

  *current_sample_rate = new_sample_rate;
  i2s_channel_disable(tx_handle);

  i2s_std_clk_config_t clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(new_sample_rate);
  i2s_channel_reconfig_std_clock(tx_handle, &clk_cfg);

  i2s_channel_enable(tx_handle);
  //printf("Clock reconfigured successfully!\n");//for debugging
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Sends PCM audio data to the I2S peripheral after applying volume scaling.
/// @param pcm_buffer pointer to the buffer containing PCM audio samples
/// @param samples number of samples per channel
/// @param channels number of audio channels (1 for mono, 2 for stereo)
/// @param hz sample rate in Hz
/// @param current_sample_rate pointer to the variable tracking the active I2S clock rate
/// @param volume pointer to the volume scaling factor (0.0f to 1.0f)
void send_pcm_to_i2s(int16_t* pcm_buffer, int samples, int channels, int hz, int* current_sample_rate, float* volume)
{
  if(samples <= 0 || channels <= 0 || channels > 2)
  {
    printf("Wrong number of samples/channels!\n");
    return;
  }

  int total_samples = samples * channels;
  for(int i = 0; i < total_samples; i++)
  {
    pcm_buffer[i] = (int16_t)(pcm_buffer[i] * *volume);//Scale volume down (e.g., 0.2f = 20% volume)
  }

  reconfigure_i2s_clock(hz, current_sample_rate);

  size_t bytes_written = 0;
  size_t data_size = samples * channels * sizeof(int16_t);
  i2s_channel_write(tx_handle, pcm_buffer, data_size, &bytes_written, portMAX_DELAY);
  //printf("Bytes were written into channel successfully!\n");//for debugging
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Decodes and streams an MP3 track to I2S while monitoring user input for playback control.
/// @param file_path file system path to the MP3 track
/// @param tracks_info pointer to the playback state and volume parameters structure
/// @param tracks array containing the list of track file paths
void play_mp3_track(const char* file_path, Tracks_info* tracks_info, char** tracks)
{
  FILE* file = fopen(file_path, "rb");
  if(!file)
  {
    printf("Failed to open the track\n");
    return;
  }

  skip_id3_header(file);

  static mp3dec_t mp3d;
  mp3dec_init(&mp3d);
  uint8_t* input_buffer = malloc(MP3_BUF_SIZE);
  int16_t* pcm_buffer = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t));
  if(!input_buffer || !pcm_buffer)
  {
    printf("Failed to allocate memory buffers!\n");
    free(input_buffer);
    free(pcm_buffer);
    fclose(file);
    return;
  }

  size_t bytes_in_buffer = 0;
  static int current_sample_rate = 0;
  bool is_channel_enabled = false;
  
  while(true)
  {
    check_serial_input(tracks_info, tracks);
    if(tracks_info->change_track)
    {
      break;
    }
    //we check the change of the play state and enable/disable the i2s
    //so it does not continue play last bytes of the track over and over
    if(tracks_info->play && !is_channel_enabled)
    {
      i2s_channel_enable(tx_handle);
      is_channel_enabled = true;
    }
    else if(!tracks_info->play && is_channel_enabled)
    {
      i2s_channel_disable(tx_handle);
      is_channel_enabled = false;
    }
    if(tracks_info->play)
    {
      refill_input_buffer(file, input_buffer, &bytes_in_buffer);
      if(bytes_in_buffer == 0)
      {
        break;
      }
      mp3dec_frame_info_t info;
      int samples = mp3dec_decode_frame(&mp3d, input_buffer, bytes_in_buffer, pcm_buffer, &info);
      if(info.frame_bytes > 0 && info.frame_bytes <= bytes_in_buffer)
      {
        if(samples > 0)
        {
          send_pcm_to_i2s(pcm_buffer, samples, info.channels, info.hz, &current_sample_rate, &tracks_info->volume);
        }
        shift_buffer(input_buffer, &bytes_in_buffer, info.frame_bytes);
      }
      else if(bytes_in_buffer > 0)
      {
        shift_buffer(input_buffer, &bytes_in_buffer, 1);
      }
      else
      {
        break;
      }
      if(feof(file) && bytes_in_buffer < 1024)
      {
        break;
      }
    }
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  free(input_buffer);
  free(pcm_buffer);
  fclose(file);
  if(is_channel_enabled)
  {
    i2s_channel_disable(tx_handle);
  }
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief FreeRTOS task that initializes audio output, loads tracks from the SD card, and manages the main playback
/// loop.
/// @param pvParameters pointer to the mounted SD card structure
void audio_task(void *pvParameters)
{
  esp_task_wdt_add(NULL);

  sdmmc_card_t* card = (sdmmc_card_t *)pvParameters;
  initialise_i2s();
  Tracks_info tracks_info = {
    .total = 0,
    .current_index = 0,
    .volume = 0.2f,
    .change_track = false,
    .play = false
  };
  char** tracks = find_all_tracks(MOUNT_POINT DIR_PATH, &tracks_info.total);
  if(!tracks)
  {
    esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
    printf("SD card unmounted.\n");
    esp_task_wdt_delete(NULL);
    vTaskDelete(NULL);
  }

  while(tracks_info.total > 0)
  {
    print_menu(&tracks_info, tracks);
    tracks_info.change_track = false;
    play_mp3_track(*(tracks + tracks_info.current_index), &tracks_info, tracks);
    if(!tracks_info.change_track)
    {
      tracks_info.current_index = (tracks_info.current_index + 1) % tracks_info.total;
    }
  }
  free_tracks(tracks, tracks_info.total);
  esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
  printf("SD card unmounted.\n");

  esp_task_wdt_delete(NULL);
  vTaskDelete(NULL);
}

//---------------------------------------------------------------------------------------------------------------------
/// @brief Application entry point. Sets stdin to non-blocking mode, mounts the SD card, and creates the audio task.
void app_main(void)
{
  fcntl(0, F_SETFL, O_NONBLOCK);//making the standard input non-blocking

  esp_vfs_fat_sdmmc_mount_config_t mount_config = {
    .format_if_mount_failed = false,
    .max_files = 5,
    .allocation_unit_size = 16 * 1024
  };

  sdmmc_card_t *card;
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.flags = SDMMC_HOST_FLAG_1BIT;

  sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
  slot_config.width = 1;
  slot_config.clk = GPIO_NUM_39;
  slot_config.cmd = GPIO_NUM_38;
  slot_config.d0  = GPIO_NUM_40;

  printf("Mounting SD card via SDMMC...\n");
  esp_err_t ret = esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &card);

  if(ret != ESP_OK)
  {
    printf("Failed to mount SD card (%s)\n", esp_err_to_name(ret));
    return;
  }
  printf("Card mounted successfully.\n");

  xTaskCreate(audio_task, "audio_task", 32768, (void*)card, 5, NULL);
}
