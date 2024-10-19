# aws_s3_uploader
MODAQ 2 package for uploading data to AWS S3 buckets

Coming soon...



If we make this subscribe to /event/write_split, we can see we=hen an mcap file is closed and ready to be uploaded:


ros2 topic echo /events/write_split

closed_file: /home/m2/Data/Bag_2024_10_19_16_45_35/Bag_2024_10_19_16_45_35_1.mcap
opened_file: /home/m2/Data/Bag_2024_10_19_16_45_35/Bag_2024_10_19_16_45_35_2.mcap
