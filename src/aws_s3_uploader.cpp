#include <rclcpp/rclcpp.hpp>
#include <std_msgs/msg/string.hpp>
#include <aws/core/Aws.h>
#include <aws/s3/S3Client.h>
#include <aws/s3/model/PutObjectRequest.h>
#include <rosbag2_interfaces/msg/write_split_event.hpp>
#include <fstream>
#include <filesystem>

class S3UploaderNode : public rclcpp::Node
{
public:
    S3UploaderNode(Aws::SDKOptions &options) : Node("s3_uploader_node"), aws_options_(options)
    {
        initializeAwsSdk();
        this->declare_parameter<std::string>("filePrefix", "/csv_test/");
        this->get_parameter("filePrefix", file_prefix_);
        this->declare_parameter<std::string>("bucketName", "surfwec-dev");
        this->get_parameter("bucketName", bucket_name_);
        this->declare_parameter<bool>("upload_mcap", false);
        upload_mcap = this->get_parameter("upload_mcap").as_bool();
        this->declare_parameter<bool>("upload_csv", true);
        upload_csv = this->get_parameter("upload_csv").as_bool();
        this->declare_parameter<bool>("delete_csv_on_success", false);
        del_csv = this->get_parameter("delete_csv_on_success").as_bool();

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
        s3_client_ = std::make_shared<Aws::S3::S3Client>();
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

        const Aws::String aws_file_name(file_name.c_str());
        const Aws::String bucket_name(bucket_name_); // <-- Change this

        Aws::S3::Model::PutObjectRequest request;
        request.SetBucket(bucket_name);
        std::filesystem::path file_path(file_name);
        Aws::String object_key = file_prefix_ + file_path.filename().string().c_str(); // Just the file name
        request.SetKey(object_key);

        std::shared_ptr<Aws::IOStream> input_data =
            Aws::MakeShared<Aws::FStream>("UploadTag", file_name.c_str(), std::ios_base::in | std::ios_base::binary);

        if (!*input_data)
        {
            RCLCPP_ERROR(this->get_logger(), "Failed to read file: %s", file_name.c_str());
            return;
        }

        request.SetBody(input_data);
        auto outcome = s3_client_->PutObject(request);

        if (outcome.IsSuccess())
        {
            RCLCPP_INFO(this->get_logger(), "Uploaded file '%s' to bucket '%s' ; deleting: '%s' ", file_name.c_str(), bucket_name.c_str(), del_csv?"true":"false");
            if (del_csv){
                std::remove(file_name.c_str());
            }
        }
        else
        {
            RCLCPP_ERROR(this->get_logger(), "Failed to upload: %s", outcome.GetError().GetMessage().c_str());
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
    bool del_csv;
};

// Main entry point
int main(int argc, char *argv[])
{
    Aws::SDKOptions options;
    Aws::InitAPI(options); // <-- Initialize here

    rclcpp::init(argc, argv);
    auto node = std::make_shared<S3UploaderNode>(options); // Pass options
    rclcpp::spin(node);
    rclcpp::shutdown();

    Aws::ShutdownAPI(options); // <-- Shutdown here
    return 0;
}