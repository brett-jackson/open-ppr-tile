#ifndef DRAINAGE_H
#define DRAINAGE_H

#define START_DATE "2002-05-01"
#define END_DATE   "2024-12-31"

typedef enum TASK_TYPE{
    NONE,
    POINT_TABLE,
    PRECIP_BATCH,
    COUNTY_HYDROLOGY
} TASK_TYPE;

int main(void);


#endif