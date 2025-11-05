#ifndef _BIG_BROTHER_H
#define _BIG_BROTHER_H

#define BB_LOG_FILE "/bb/fs.log"
#define BB_DIRNAME "/bb"
#define LOG_FILE_BASENAME "fs"
#define LOG_FILE_EXTENSION "log"

#include "fat_file.h"

int bb_is_log_file_dentry(fat_dir_entry dir_entry);

int bb_is_log_filepath(char *filepath);

int bb_is_log_dirpath(char *filepath);

int bb_create_new_log_files(fat_volume vol);
bool bb_verify_orphan_directory(fat_volume vol, u32 cluster);
int bb_init_log_dir(fat_volume vol);
int bb_create_bb_directory_in_cluster(fat_volume vol, u32 cluster);
// Ejemplos de funciones que tal vez les sean utiles
u32 search_bb_orphan_dir_cluster(fat_volume vol);
int bb_create_orphan_directory(fat_volume vol, u32 *out_cluster);
int bb_init_log_dir(fat_volume vol);

#endif