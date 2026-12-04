#include <rclcpp/rclcpp.hpp>
#include <std_msgs/msg/string.hpp>
#include <aws/core/Aws.h>
#include <aws/s3/S3Client.h>
#include <aws/s3/model/PutObjectRequest.h>
#include <rosbag2_interfaces/msg/write_split_event.hpp>
#include <fstream>
#include <filesystem>
#include <signal.h>
#include <chrono>
#include <thread>

class S3UploaderNode : public rclcpp::Node
{
public:
    S3UploaderNode(Aws::SDKOptions &options) : Node("s3_uploader_node"), aws_options_(options)
    {
        this->declare_parameter<std::string>("filePrefix", "/csv_test/");
        this->get_parameter("filePrefix", file_prefix_);
        this->declare_parameter<std::string>("bucketName", "surfwec-dev");
        this->get_parameter("bucketName", bucket_name_);
        const auto region = this->declare_parameter<std::string>("region", "");
        if (!region.empty())
        {
            client_config_.region = region.c_str();
        }
        initializeAwsSdk();
        this->declare_parameter<bool>("upload_mcap", false);
        upload_mcap = this->get_parameter("upload_mcap").as_bool();
        this->declare_parameter<bool>("upload_csv", true);
        upload_csv = this->get_parameter("upload_csv").as_bool();
        this->declare_parameter<bool>("delete_file_on_success", false);
        del_file = this->get_parameter("delete_file_on_success").as_bool();
        this->declare_parameter<int>("max_files_in_retry_buffer", 3);
        max_files_in_retry_buffer = (size_t) this->get_parameter("max_files_in_retry_buffer").as_int();

        subscriber_ = this->create_subscription<rosbag2_interfaces::msg::WriteSplitEvent>(
            "/events/write_split", 10,
            std::bind(&S3UploaderNode::uploadCallback, this, std::placeholders::_1));

        RCLCPP_INFO(this->get_logger(), "S3UploaderNode started and subscribed to /events/write_split");

    }

    ~S3UploaderNode()
    {
    }

private:
    void initializeAwsSdk()
    {
        // Uses default credentials from ~/.aws/credentials and config from ~/.aws/config
        s3_client_ = std::make_shared<Aws::S3::S3Client>(client_config_);
        failed_files.clear();
        RCLCPP_INFO(this->get_logger(), "S3 client region: %s", client_config_.region.c_str());
    }

    void uploadCallback(const rosbag2_interfaces::msg::WriteSplitEvent::SharedPtr msg)
    {
        const std::string file_name = msg->closed_file;

        bool is_mcap = file_name.find(".mcap") != std::string::npos;
        bool is_csv = file_name.find(".csv") != std::string::npos;


        if ((is_mcap && !upload_mcap) || (is_csv && !upload_csv))
        {
            RCLCPP_INFO(this->get_logger(), "Skipping upload for: %s", file_name.c_str());
            return;
        }

        RCLCPP_INFO(this->get_logger(), "filepath to upload: %s", file_name.c_str());

        const Aws::String bucket_name(bucket_name_);
        std::filesystem::path file_path(file_name);
        Aws::String object_key = file_prefix_ + file_path.filename().string().c_str();

        // Retry upload with exponential backoff
        const int max_retries = 3;
        int retry_delay_ms = 5000;

        for (int attempt = 0; attempt < max_retries; attempt++)
        {
            if (attempt > 0)
            {
                RCLCPP_WARN(this->get_logger(), "Retrying upload (attempt %d/%d) after %dms...", 
                           attempt + 1, max_retries, retry_delay_ms);
                std::this_thread::sleep_for(std::chrono::milliseconds(retry_delay_ms));
                retry_delay_ms *= 2; // Exponential backoff
            }

            // Recreate S3 client on retry to handle connection issues
            if (attempt > 0)
            {
                s3_client_ = std::make_shared<Aws::S3::S3Client>(client_config_);
            }

            Aws::S3::Model::PutObjectRequest request;
            request.SetBucket(bucket_name);
            request.SetKey(object_key);

            std::shared_ptr<Aws::IOStream> input_data =
                Aws::MakeShared<Aws::FStream>("UploadTag", file_name.c_str(), 
                                             std::ios_base::in | std::ios_base::binary);

            if (!*input_data)
            {
                RCLCPP_ERROR(this->get_logger(), "Failed to read file: %s", file_name.c_str());
                return;
            }

            request.SetBody(input_data);
            auto outcome = s3_client_->PutObject(request);

            if (outcome.IsSuccess())
            {
                RCLCPP_INFO(this->get_logger(), "Uploaded file '%s' to bucket '%s' ; deleting: '%s' ", 
                           file_name.c_str(), bucket_name.c_str(), del_file?"true":"false");
                if (del_file){
                    std::remove(file_name.c_str());
                }
                
                // After successful upload, retry any previously failed files
                retryFailedUploads();
                
                return; // Success - exit retry loop
            }
            else
            {
                RCLCPP_ERROR(this->get_logger(), "Failed to upload (attempt %d/%d): %s", 
                            attempt + 1, max_retries, outcome.GetError().GetMessage().c_str());
                
                // Don't retry if it's not a network error
                auto error_type = outcome.GetError().GetErrorType();
                if (error_type != Aws::S3::S3Errors::NETWORK_CONNECTION &&
                    error_type != Aws::S3::S3Errors::REQUEST_TIMEOUT)
                {
                    RCLCPP_ERROR(this->get_logger(), "Non-retryable error, giving up. Error: %d", (int) error_type);
                    
                    // Limit failed_files to 3 entries (FIFO)
                    if (failed_files.size() >= max_files_in_retry_buffer) {
                        RCLCPP_WARN(this->get_logger(), "Failed files limit reached. Removing oldest: %s", failed_files.front().c_str());
                        failed_files.erase(failed_files.begin());
                    }
                    failed_files.push_back(file_name);
                    return;
                }
            }
        }

        RCLCPP_ERROR(this->get_logger(), "Failed to upload '%s' after %d attempts. Will retry later...", 
                    file_name.c_str(), max_retries);
        
        // Limit failed_files to 3 entries (FIFO)
        if (failed_files.size() >= max_files_in_retry_buffer) {
            RCLCPP_WARN(this->get_logger(), "Failed files limit reached. Removing oldest: %s", failed_files.front().c_str());
            failed_files.erase(failed_files.begin());
        }
        failed_files.push_back(file_name);
    }

    void retryFailedUploads()
    {
        if (failed_files.empty())
        {
            return; // No failed files to retry
        }

        RCLCPP_INFO(this->get_logger(), "Retrying %zu previously failed upload(s)...", failed_files.size());
        
        // Create a copy to iterate over, so we can modify the original vector
        std::vector<std::string> files_to_retry = failed_files;
        
        for (const auto& file_name : files_to_retry)
        {
            // Check if file still exists
            if (!std::filesystem::exists(file_name))
            {
                RCLCPP_WARN(this->get_logger(), "Failed file no longer exists: %s", file_name.c_str());
                // Remove from failed_files list
                failed_files.erase(std::remove(failed_files.begin(), failed_files.end(), file_name), failed_files.end());
                continue;
            }

            std::filesystem::path file_path(file_name);
            Aws::String object_key = file_prefix_ + file_path.filename().string().c_str();
            const Aws::String bucket_name(bucket_name_);

            Aws::S3::Model::PutObjectRequest request;
            request.SetBucket(bucket_name);
            request.SetKey(object_key);

            std::shared_ptr<Aws::IOStream> input_data =
                Aws::MakeShared<Aws::FStream>("UploadTag", file_name.c_str(), 
                                             std::ios_base::in | std::ios_base::binary);

            if (!*input_data)
            {
                RCLCPP_ERROR(this->get_logger(), "Failed to read file during retry: %s", file_name.c_str());
                continue; // Keep in failed_files list for next attempt
            }

            request.SetBody(input_data);
            auto outcome = s3_client_->PutObject(request);

            if (outcome.IsSuccess())
            {
                RCLCPP_INFO(this->get_logger(), "Successfully uploaded previously failed file: %s", file_name.c_str());
                if (del_file)
                {
                    std::remove(file_name.c_str());
                }
                // Remove from failed_files list
                failed_files.erase(std::remove(failed_files.begin(), failed_files.end(), file_name), failed_files.end());
            }
            else
            {
                RCLCPP_WARN(this->get_logger(), "Retry upload failed for: %s - %s", 
                           file_name.c_str(), outcome.GetError().GetMessage().c_str());
                // Keep in failed_files list for next attempt
            }
        }

        if (failed_files.empty())
        {
            RCLCPP_INFO(this->get_logger(), "All previously failed uploads have been completed!");
        }
        else
        {
            RCLCPP_INFO(this->get_logger(), "%zu file(s) still pending upload", failed_files.size());
        }
    }

    void cleanupAwsSdk()
    {
        Aws::ShutdownAPI(aws_options_);
    }
    Aws::SDKOptions &aws_options_;
    Aws::S3::S3ClientConfiguration client_config_;
    std::shared_ptr<Aws::S3::S3Client> s3_client_;
    rclcpp::Subscription<rosbag2_interfaces::msg::WriteSplitEvent>::SharedPtr subscriber_;
    std::string file_prefix_;
    std::string bucket_name_;
    bool upload_mcap;
    bool upload_csv;
    bool del_file;
    size_t max_files_in_retry_buffer;
    std::vector<std::string> failed_files;
};

// Main entry point
int main(int argc, char *argv[])
{
    // Ignore SIGPIPE to prevent crashes when writing to broken network connections
    signal(SIGPIPE, SIG_IGN);

    Aws::SDKOptions options;
    Aws::InitAPI(options); // <-- Initialize here

    rclcpp::init(argc, argv);
    auto node = std::make_shared<S3UploaderNode>(options); // Pass options
    rclcpp::spin(node);
    rclcpp::shutdown();

    Aws::ShutdownAPI(options); // <-- Shutdown here
    return 0;
}