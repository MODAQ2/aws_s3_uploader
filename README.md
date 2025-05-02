# aws_s3_uploader
MODAQ 2 package for uploading data to AWS S3 buckets




If we make this subscribe to /event/write_split, we can see we=hen an mcap file is closed and ready to be uploaded:


ros2 topic echo /events/write_split

closed_file: /home/m2/Data/Bag_2024_10_19_16_45_35/Bag_2024_10_19_16_45_35_1.mcap
opened_file: /home/m2/Data/Bag_2024_10_19_16_45_35/Bag_2024_10_19_16_45_35_2.mcap



AWS S3 SDK Build Instructions (April 2025):

```bash
#install prereq's
sudo apt-get install libcurl4-openssl-dev libssl-dev uuid-dev zlib1g-dev libpulse-dev
```

Clone repo, build and install:
```bash
cd ~
git clone --recurse-submodules https://github.com/aws/aws-sdk-cpp

cd aws-sdk-cpp

mkdir sdk_build
cd sdk_build
# only build S3 library
cmake ../aws-sdk-cpp -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/usr/local/ -DCMAKE_INSTALL_PREFIX=/usr/local/ -DBUILD_ONLY="s3"

make

sudo make install

#this installs the sdk libraries in /usr/local/

```

This repo requires the bag_recorder node to be running. 

https://github.com/NREL-MODAQ2/bag_recorder
